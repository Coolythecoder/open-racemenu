// SPDX-License-Identifier: GPL-3.0-or-later
#include "StartupCache.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace
{
	using namespace openrm;
	namespace fs = std::filesystem;

	void expect(bool a_ok, const char* a_what)
	{
		if (!a_ok) {
			throw std::runtime_error(a_what);
		}
	}

	struct Fixture
	{
		fs::path root = fs::temp_directory_path() / ("openrm-demand-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
		Fixture() { expect(fs::create_directory(root), "temporary folder collision"); }
		~Fixture()
		{
			std::error_code error;
			fs::remove_all(root, error);
		}
	};

	Bytes source(const std::string& a_path)
	{
		Bytes bytes(1024);
		std::copy(a_path.begin(), a_path.end(), bytes.begin());
		return bytes;
	}

	Job job(std::uint32_t a_id)
	{
		const auto name = "Part" + std::to_string(a_id);
		return { a_id, name, { Model{ "meshes\\" + name + ".nif", {}, {}, false } }, PartKind::kHair, Variant::kOnly };
	}

	void seed(const fs::path& a_root, const std::vector<Job>& a_jobs)
	{
		fs::create_directories(a_root / "objects");
		StartupIndex index(a_root / "index.jsonl");
		Bytes image(thumbnail::FILE_BYTES);
		std::memcpy(image.data(), thumbnail::HEADER.data(), thumbnail::HEADER_BYTES);
		for (const auto& item : a_jobs) {
			const auto& path = item.models.front().path;
			const auto key = JobSlot(item);
			index.Remember(Palette{}.Mix(StartupIndex::Recipe(item)), { key, { { path, AssetDigest(source(path)) } } });
			std::ofstream out(a_root / "objects" / (thumbnail::FileStem(key) + ".dds"), std::ios::binary);
			out.write(reinterpret_cast<const char*>(image.data()), image.size());
			expect(static_cast<bool>(out), "fixture write");
		}
	}
}

int main()
try {
	using namespace openrm;
	Fixture fixture;
	std::vector<Job> catalog;
	for (std::uint32_t id = 1; id <= 128; ++id) {
		catalog.push_back(job(id));
	}
	StartupCache requested(fixture.root, 1, catalog);
	std::vector<std::string> reads;
	const ReadAsset read = [&](const std::string& a_path) {
		reads.push_back(a_path);
		return source(a_path);
	};
	expect(!requested.HasRequests() && !requested.RunRequested(read).jobs && reads.empty() && fs::is_empty(fixture.root),
		"startup must not create files, scan the journal or read assets");
	seed(fixture.root, catalog);
	StartupCache all(fixture.root, 2, catalog);
	const auto full = all.Run(read, true);
	expect(full.reused == catalog.size() && reads.size() == catalog.size(), "full tool pass");
	reads.clear();

	// A cached image from a different load order must survive a partial pass.
	const auto unseen = job(500);
	seed(fixture.root, { unseen });
	{
		StartupIndex index(fixture.root / "index.jsonl");
		const auto two = job(128);
		const auto model = two.models.front().path;
		const std::string diffuse = "textures\\A.dds";
		index.Remember(Palette{}.Mix(StartupIndex::Recipe(two)),
			{ JobSlot(two), { { model, AssetDigest(source(model)) }, { diffuse, AssetDigest(source(diffuse)) } } });
	}
	requested.Prioritize({ 10, 11, 12 });
	requested.Prioritize({});
	expect(!requested.HasRequests() && !requested.RunRequested(read).jobs && reads.empty(), "closing an unstarted window");
	requested.Prioritize({ 8, 9 });
	requested.Prioritize({ 1, 2, 3, 1, 2, 3, 99999 });
	const auto window = requested.RunRequested([&](const std::string& a_path) {
		if (reads.empty()) {
			requested.Prioritize({ 1, 3, 4, 4 });
		}
		return read(a_path);
	}, true);
	expect(window.jobs == 3 && window.reused == 3 && window.sourceReads == 3 && window.sourceBytes == 3072 &&
		reads == std::vector<std::string>{ job(1).models[0].path, job(3).models[0].path, job(4).models[0].path } &&
		requested.Status(2) == ImageStatus::kPending && requested.Status(99999) == ImageStatus::kFailed &&
		requested.Key(4) == JobSlot(job(4)), "stale requests, duplicate work or omitted replacement");
	requested.Prioritize({ 1, 4, 3, 4 });
	const auto again = requested.RunRequested(read);
	expect(!requested.HasRequests() && !again.jobs && reads.size() == 3, "warm revisit must not touch source assets");

	std::vector<std::uint32_t> ids;
	for (std::uint32_t i = 5; i <= 128; ++i) {
		ids.push_back(i);
	}
	requested.Prioritize(ids);
	const auto bounded = requested.RunRequested(read, true);
	expect(bounded.reused == StartupCache::MAX_PRIORITY && !requested.HasRequests() &&
		requested.Status(5 + StartupCache::MAX_PRIORITY) == ImageStatus::kPending, "oversized window");
	// Exercise the same condition-variable wake as the sleeping game worker.
	std::thread later([&] { requested.Prioritize({ 127 }); });
	requested.WaitForRequests();
	later.join();
	expect(requested.RunRequested(read, true).reused == 1 && requested.Status(127) == ImageStatus::kReady,
		"late window after idle");
	std::vector<std::size_t> remaining;
	requested.Prioritize({ 128 });
	const auto two = requested.RunRequested([&](const std::string& a_path, std::size_t a_remaining) {
		remaining.push_back(a_remaining);
		return source(a_path);
	}, true);
	expect(two.reused == 1 && remaining == std::vector<std::size_t>{ THUMBNAIL_SCENE_LIMIT, THUMBNAIL_SCENE_LIMIT - 1024 },
		"the game reader must receive the remaining budget before allocating");
	expect(fs::exists(fixture.root / "objects" / (thumbnail::FileStem(JobSlot(unseen)) + ".dds")) &&
		StartupIndex(fixture.root / "index.jsonl").Find(Palette{}.Mix(StartupIndex::Recipe(unseen))),
		"partial pass pruned an unseen image");
	StartupCache cold(fixture.root / "cold", 3, catalog);
	cold.Prioritize({ 14 });
	const auto missing = cold.RunRequested([](const std::string&) { return Bytes{}; }, true);
	expect(missing.jobs == 1 && missing.failed == 1 && missing.sourceReads == 1 && !cold.HasRequests() &&
		cold.Status(14) == ImageStatus::kFailed && cold.Status(15) == ImageStatus::kPending, "isolated cold miss");

	std::size_t loads = 0;
	StartupAssets assets([&](const std::string& path) { ++loads; return source(path); }, 1);
	assets.BeginDemandJob();
	const auto digest = assets.Digest("large");
	expect(AssetDigest(assets.Read("large")) == digest && loads == 1, "stale warm asset was read twice");
	assets.BeginDemandJob();
	(void)assets.Read("large");
	expect(loads == 2, "large source retained across jobs");
	std::cout << "Synthetic warm head-part catalog " << catalog.size() << ": full scan " << full.sourceReads
		<< " source reads / " << full.sourceBytes << " bytes, startup 0, changed window " << window.sourceReads
		<< " / " << window.sourceBytes << " bytes, warm revisit " << again.sourceReads << ", capped " << bounded.jobs << '\n';
	return 0;
} catch (const std::exception& e) {
	std::cerr << e.what() << '\n';
	return 1;
}
