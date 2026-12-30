#include "StartupCache.h"
#include "CacheFile.h"
#include "StartupIndex.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <thread>
#include <unordered_set>

namespace openrm
{
	namespace
	{
		using Clock = std::chrono::steady_clock;
		constexpr std::size_t PROGRESS_EVERY = 64;

		double elapsed_ms(Clock::time_point a_from) { return std::chrono::duration<double, std::milli>(Clock::now() - a_from).count(); }
	}

	struct StartupCache::Pass
	{
		Pass(const std::filesystem::path& a_directory, StartupSummary& a_summary, Clock::time_point a_started, const BoundedReader& a_read,
			bool a_software, StartupIndex& a_index, bool a_demand = false, bool a_append = false) :
			summary(a_summary), started(a_started), log(a_directory / "startup.log", a_append ? std::ios::app : std::ios::trunc),
			assets([this, &a_read](const std::string& a_path) {
				auto bytes = a_read(a_path, THUMBNAIL_SCENE_LIMIT - jobBytes);
				++summary.sourceReads;
				summary.sourceBytes += bytes.size();
				if (demand && (bytes.size() > THUMBNAIL_ASSET_LIMIT || bytes.size() > THUMBNAIL_SCENE_LIMIT - jobBytes)) {
					throw std::runtime_error("Thumbnail source budget exceeded");
				}
				if (demand) {
					jobBytes += bytes.size();
				}
				return bytes;
			}, a_demand ? 16u * 1024 * 1024 : StartupAssets::DEFAULT_BUDGET),
			index(a_index), software(a_software), demand(a_demand)
		{
		}

		// members
		StartupSummary&                               summary;
		Clock::time_point                             started;
		std::ofstream                                 log;
		StartupAssets                                 assets;
		StartupIndex&                                 index;
		bool                                          software;
		bool                                          demand;
		std::size_t                                   jobBytes{ 0 };
		std::unique_ptr<Renderer>                     renderer;
	};

	StartupCache::StartupCache(std::filesystem::path a_directory, std::uint32_t a_session, std::vector<Job> a_jobs, Palette a_palette) :
		directory(std::move(a_directory)), sessionID(a_session), palette(a_palette), jobs(std::move(a_jobs))
	{
		for (const auto& job : jobs) {
			states.emplace(JobSlot(job), ImageStatus::kPending);
			bySlot.emplace(JobSlot(job), &job);
		}
	}

	ImageStatus StartupCache::Status(std::uint32_t a_id, bool a_female) const
	{
		std::scoped_lock guard(mutex);
		const auto       slot = Resolve(a_id, a_female);
		return slot ? states.at(*slot) : ImageStatus::kFailed;
	}

	std::uint64_t StartupCache::Key(std::uint32_t a_id, bool a_female) const
	{
		std::scoped_lock guard(mutex);
		const auto       slot = Resolve(a_id, a_female);
		if (!slot) {
			return 0;
		}
		const auto found = keys.find(*slot);
		return found == keys.end() ? 0 : found->second;
	}

	void StartupCache::Prioritize(const std::vector<std::uint32_t>& a_ids, bool a_female)
	{
		{
			std::scoped_lock guard(mutex);
			priority.clear();
			for (const auto id : a_ids) {
				if (priority.size() >= MAX_PRIORITY) {
					break;
				}
				if (const auto slot = Resolve(id, a_female); slot && !std::ranges::contains(priority, *slot)) {
					priority.push_back(*slot);
				}
			}
		}
		available.notify_one();
	}

	bool StartupCache::HasPendingWindow() const
	{
		return std::ranges::any_of(priority, [&](auto a_slot) { return states.at(a_slot) == ImageStatus::kPending; });
	}

	bool StartupCache::HasRequests() const
	{
		std::scoped_lock guard(mutex);
		return HasPendingWindow();
	}

	void StartupCache::WaitForRequests()
	{
		std::unique_lock guard(mutex);
		available.wait(guard, [this] { return HasPendingWindow(); });
	}

	StartupSummary StartupCache::RunRequested(const ReadAsset& a_read, bool a_software) noexcept
	{
		return RunRequested([&](const std::string& a_path, std::size_t) { return a_read(a_path); }, a_software);
	}

	StartupSummary StartupCache::RunRequested(const BoundedReader& a_read, bool a_software) noexcept
	{
		std::scoped_lock single(runner);
		StartupSummary summary;
		if (!HasRequests()) {
			return summary;
		}
		const auto started = Clock::now();
		try {
			// Retain only bounded index metadata between bursts. The source
			// LRU, private D3D device and renderer die when the window is idle.
			const bool append = demandIndex != nullptr;
			if (!append) {
				std::filesystem::create_directories(directory / "objects");
				demandIndex = std::make_unique<StartupIndex>(directory / "index.jsonl", true);
				summary.indexMs = elapsed_ms(started);
			}
			Pass pass(directory, summary, started, a_read, a_software, *demandIndex, true, append);
			if (!append) {
				pass.log << std::format("On-demand head-part thumbnails: {} catalog images; indexed in {:.1f} ms\n", jobs.size(), summary.indexMs);
				if (pass.index.Unreadable()) {
					pass.log << std::format("Index: {} unreadable entries ({})\n", pass.index.Unreadable(), pass.index.Error());
				}
			}
			DrainPriority(pass);
			summary.totalMs = elapsed_ms(started);
			pass.log << std::format("Requested={} / {} ready={} reused={} failed={} source reads={} bytes={} elapsed={:.1f} ms\n",
				summary.jobs, jobs.size(), summary.reused + summary.rendered, summary.reused, summary.failed,
				summary.sourceReads, summary.sourceBytes, summary.totalMs);
			// No catalog scan or pruning here. Other windows' images remain valid.
		} catch (const std::exception& e) {
			Abort(summary, e.what());
		} catch (...) {
			Abort(summary, "unknown error");
		}
		return summary;
	}

	StartupSummary StartupCache::Run(const ReadAsset& a_read, bool a_software) noexcept
	{
		std::scoped_lock single(runner);
		const auto     started = Clock::now();
		StartupSummary summary;
		summary.jobs = jobs.size();
		{
			std::unordered_set<std::uint32_t> ids;
			for (const auto& job : jobs) {
				ids.insert(job.formID);
				if (job.variant != Variant::kOnly) {
					++summary.variants;
				}
			}
			summary.parts = ids.size();
		}
		const auto abort = [&](std::string a_error) {
			summary.totalMs = elapsed_ms(started);
			Abort(summary, std::move(a_error));
		};
		try {
			std::filesystem::create_directories(directory / "objects");
			demandIndex.reset();
			StartupIndex index(directory / "index.jsonl");
			const BoundedReader tool = [&](const std::string& a_path, std::size_t) { return a_read(a_path); };
			Pass pass(directory, summary, started, tool, a_software, index);
			LogCatalog(pass);
			if (pass.index.Unreadable()) {
				pass.log << std::format("Index: {} unreadable entries skipped ({})\n", pass.index.Unreadable(), pass.index.Error());
			}
			std::vector<const Job*> pending;
			for (const auto& job : jobs) {
				DrainPriority(pass);
				if (StatusOf(JobSlot(job)) == ImageStatus::kPending && !TryWarm(pass, job)) {
					pending.push_back(&job);
				}
			}
			pass.log << std::format("Indexed cache: ready={} pending={} after {:.1f} s\n", summary.reused, pending.size(), elapsed_ms(started) / 1000);
			pass.log.flush();
			for (const auto next : pending) {
				DrainPriority(pass);
				if (StatusOf(JobSlot(*next)) == ImageStatus::kPending) {
					Prepare(pass, *next);
				}
			}
			summary.totalMs = elapsed_ms(started);
			pass.log << std::format("Complete: rendered={} reused={} failed={}\n{}\n", summary.rendered, summary.reused, summary.failed, Describe(summary));
			PruneIndex(pass);
		} catch (const std::exception& e) {
			abort(e.what());
		} catch (...) {
			abort("unknown error");
		}
		return summary;
	}

	std::string StartupCache::Describe(const StartupSummary& a_s)
	{
		auto text = std::format(
			"Head-part thumbnails: {} images for {} parts ({} male/female variants); "
			"rendered {} ({} with missing files), reused {}, failed {}{}; "
			"total {:.1f} s (cache check {:.1f} s, load {:.1f} s, render+encode {:.1f} s, pacing {:.1f} s)",
			a_s.jobs, a_s.parts, a_s.variants,
			a_s.rendered, a_s.partial, a_s.reused, a_s.failed, a_s.aborted ? std::format(", ABORTED ({})", a_s.error) : "",
			a_s.totalMs / 1000, a_s.indexMs / 1000, a_s.loadMs / 1000, a_s.renderMs / 1000, a_s.idleMs / 1000);
		if (a_s.rendered) {
			text += std::format("; {:.0f} ms per new image", (a_s.loadMs + a_s.renderMs) / a_s.rendered);
		}
		return text;
	}

	std::optional<std::uint64_t> StartupCache::Resolve(std::uint32_t a_id, bool a_female) const
	{
		const Variant order[]{ a_female ? Variant::kFemale : Variant::kMale, Variant::kOnly, a_female ? Variant::kMale : Variant::kFemale };
		for (const auto variant : order) {
			if (states.contains(JobSlot(a_id, variant))) {
				return JobSlot(a_id, variant);
			}
		}
		return std::nullopt;
	}

	void StartupCache::Publish(std::uint64_t a_slot, ImageStatus a_status, std::uint64_t a_key)
	{
		std::scoped_lock guard(mutex);
		keys[a_slot] = a_key;
		states[a_slot] = a_status;
	}

	ImageStatus StartupCache::StatusOf(std::uint64_t a_slot) const
	{
		std::scoped_lock guard(mutex);
		return states.at(a_slot);
	}

	std::filesystem::path StartupCache::ObjectPath(std::uint64_t a_key) const { return directory / "objects" / (thumbnail::FileStem(a_key) + ".dds"); }

	std::uint64_t StartupCache::Recipe(const Job& a_job) const { return palette.Mix(StartupIndex::Recipe(a_job)); }

	void StartupCache::LogCatalog(Pass& a_pass) const
	{
		const auto& summary = a_pass.summary;
		a_pass.log << std::format("Startup head-part catalog: {} images for {} parts ({} male/female head variants)\n", jobs.size(), summary.parts, summary.variants)
				   << std::format("DDS format: BC7 UNORM, {}x{}, straight alpha, one mip\n", thumbnail::SIZE, thumbnail::SIZE)
				   << "DDS writer: direct; publish only after flush and close\n";
		std::unordered_map<std::uint32_t, std::size_t> counts;
		for (const auto& job : jobs) {
			++counts[static_cast<std::uint32_t>(job.kind)];
		}
		for (const auto& [kind, count] : counts) {
			a_pass.log << std::format("Part type {}: {}\n", kind, count);
		}
		a_pass.log.flush();
	}

	void StartupCache::LogProgress(Pass& a_pass) const
	{
		const auto& summary = a_pass.summary;
		const auto  completed = summary.rendered + summary.reused + summary.failed;
		if (completed % PROGRESS_EVERY == 0) {
			a_pass.log << std::format("Progress: {} / {} after {:.1f} s\n", completed, jobs.size(), elapsed_ms(a_pass.started) / 1000);
			a_pass.log.flush();
		}
	}

	bool StartupCache::TryWarm(Pass& a_pass, const Job& a_job)
	{
		const auto checked = Clock::now();
		bool       hit = false;
		try {
			if (const auto entry = a_pass.index.Find(Recipe(a_job)); entry && (!a_pass.demand || entry->assets.size() <= 128) && cache::Valid(ObjectPath(entry->key))) {
				hit = std::ranges::all_of(entry->assets, [&](const auto& a_item) { return a_pass.assets.Digest(a_item.first) == a_item.second; });
				if (hit) {
					++a_pass.summary.reused;
					Publish(JobSlot(a_job), ImageStatus::kReady, entry->key);
				}
			}
		} catch (const std::exception& e) {
			a_pass.log << std::format("{:x} {}: cached image not checked: {}\n", a_job.formID, a_job.name, e.what());
		}
		a_pass.summary.indexMs += elapsed_ms(checked);
		return hit;
	}

	void StartupCache::Prepare(Pass& a_pass, const Job& a_job)
	{
		a_pass.jobBytes = 0;
		if (a_pass.demand) {
			a_pass.assets.BeginDemandJob();
		}
		if (TryWarm(a_pass, a_job)) {
			LogProgress(a_pass);
			return;
		}
		auto& summary = a_pass.summary;
		auto& log = a_pass.log;
		try {
			StartupEntry entry;
			const auto   loading = Clock::now();
			const auto   scene = LoadScene(
				a_job,
				[&](const std::string& a_path) {
					auto bytes = a_pass.assets.Read(a_path);
					entry.assets[a_path] = a_pass.assets.Digest(a_path);
					return bytes;
				},
				[&](const std::string& a_path) { return a_pass.assets.Digest(a_path); }, a_pass.demand);
			summary.loadMs += elapsed_ms(loading);
			if (!scene.missing.empty()) {
				++summary.partial;
				log << std::format("{:x} {}: rendered without", a_job.formID, a_job.name);
				for (const auto& item : scene.missing) {
					log << " " << item;
				}
				log << "\n";
			}
			const auto key = palette.Mix(scene.fingerprint);
			const auto object = ObjectPath(key);
			if (cache::Valid(object)) {
				++summary.reused;
			} else {
				const auto rendering = Clock::now();
				if (!a_pass.renderer) {
					a_pass.renderer = std::make_unique<Renderer>(a_pass.software, palette);
				}
				if (!a_pass.renderer->Save(scene, object)) {
					// a removed device stays removed, the next job gets a new one
					a_pass.renderer.reset();
					throw std::runtime_error("Render/readback failed");
				}
				summary.renderMs += elapsed_ms(rendering);
				++summary.rendered;
			}
			entry.key = key;
			a_pass.index.Remember(Recipe(a_job), std::move(entry));
			Publish(JobSlot(a_job), ImageStatus::kReady, key);
		} catch (const std::exception& e) {
			++summary.failed;
			Publish(JobSlot(a_job), ImageStatus::kFailed);
			log << std::format("{:x} {}: {}\n", a_job.formID, a_job.name, e.what());
			log.flush();
		}
		LogProgress(a_pass);
		const auto idle = Clock::now();
		std::this_thread::sleep_for(PACING);
		summary.idleMs += elapsed_ms(idle);
	}

	void StartupCache::DrainPriority(Pass& a_pass)
	{
		std::unordered_set<std::uint32_t> parts;
		while (!a_pass.demand || a_pass.summary.jobs < MAX_PRIORITY) {
			const Job* next = nullptr;
			{
				std::scoped_lock guard(mutex);
				const auto       found = std::ranges::find_if(priority, [&](std::uint64_t a_slot) { return states.at(a_slot) == ImageStatus::kPending; });
				if (found != priority.end()) {
					next = bySlot.at(*found);
				}
			}
			if (!next) {
				return;
			}
			if (a_pass.demand) {
				++a_pass.summary.jobs;
				parts.insert(next->formID);
				a_pass.summary.parts = parts.size();
				if (next->variant != Variant::kOnly) {
					++a_pass.summary.variants;
				}
			}
			Prepare(a_pass, *next);
		}
	}

	void StartupCache::PruneIndex(Pass& a_pass)
	{
		std::unordered_set<std::uint64_t> current;
		std::unordered_set<std::uint64_t> live;
		for (const auto& job : jobs) {
			current.insert(Recipe(job));
		}
		{
			std::scoped_lock guard(mutex);
			for (const auto& [slot, key] : keys) {
				live.insert(key);
			}
		}
		std::size_t removed = 0;
		for (const auto key : a_pass.index.Compact(current)) {
			std::error_code error;
			if (!live.contains(key) && std::filesystem::remove(ObjectPath(key), error)) {
				++removed;
			}
		}
		a_pass.log << std::format("Outdated images removed: {}\n", removed);
	}

	void StartupCache::Abort(StartupSummary& a_summary, std::string a_error)
	{
		a_summary.aborted = true;
		a_summary.error = std::move(a_error);
		std::scoped_lock guard(mutex);
		for (auto& [slot, state] : states) {
			if (state == ImageStatus::kPending) {
				state = ImageStatus::kFailed;
			}
		}
	}
}
