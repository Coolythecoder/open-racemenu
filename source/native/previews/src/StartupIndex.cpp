#include "StartupIndex.h"

#include <algorithm>
#include <cctype>
#include <glaze/json.hpp>
#include <stdexcept>

namespace openrm::detail
{
	struct JournalLine
	{
		std::optional<int>                                  version;
		std::optional<std::uint64_t>                        recipe;
		std::optional<std::uint64_t>                        key;
		std::optional<std::map<std::string, std::uint64_t>> assets;
	};

	// keys in alphabetical order, as the journal has always been written
	struct JournalRecord
	{
		std::map<std::string, std::uint64_t> assets;
		std::uint64_t                        key{ 0 };
		std::uint64_t                        recipe{ 0 };
		int                                  version{ 0 };
	};

	using Swap = std::tuple<std::string, std::string>;
	using RecipeModel = std::tuple<std::string, std::string, std::vector<Swap>, bool>;

	struct EscapedOpts : glz::opts
	{
		bool escape_control_characters{ true };
	};

	// written like the journal always was: control characters as \u001f, in lower case
	template <class T>
	std::string json_text(const T& a_value)
	{
		std::string text;
		if (const auto failed = glz::write<EscapedOpts{}>(a_value, text)) {
			throw std::runtime_error(glz::format_error(failed));
		}
		for (std::size_t i = 0; i < text.size(); ++i) {
			if (text[i] != '\\') {
				continue;
			}
			if (text[i + 1] == 'u') {
				for (std::size_t h = i + 2; h < i + 6; ++h) {
					text[h] = static_cast<char>(std::tolower(static_cast<unsigned char>(text[h])));
				}
			}
			++i;
		}
		return text;
	}

	// the text that is hashed into the cache key; must stay byte for byte the same
	struct RecipeText
	{
		std::uint32_t            kind{ 0 };
		std::vector<RecipeModel> models;
		std::string              scene;
	};
}

namespace openrm
{
	namespace
	{
		constexpr int            JOURNAL_VERSION = 1;
		constexpr std::size_t    MAX_LINE = 1024 * 1024;
		constexpr std::uintmax_t MAX_FILE = 256ull * 1024 * 1024;
		constexpr std::size_t    MAX_ASSETS = 1024;
		constexpr std::uintmax_t DEMAND_FILE = 16ull * 1024 * 1024;
		constexpr std::size_t    DEMAND_ASSETS = 65536;

		bool valid_asset(const std::string& a_asset)
		{
			return (a_asset.starts_with("meshes\\") || a_asset.starts_with("textures\\")) && !a_asset.contains("..") && !a_asset.contains(':');
		}
	}

	StartupAssets::StartupAssets(ReadAsset a_source, std::size_t a_budget) :
		source(std::move(a_source)), budget(a_budget)
	{
	}

	void StartupAssets::BeginDemandJob()
	{
		checked.clear();
		demand = true;
	}

	Bytes StartupAssets::Read(const std::string& a_path)
	{
		if (auto retained = checked.extract(a_path); !retained.empty()) {
			return std::move(retained.mapped());
		}
		if (const auto found = bytes.find(a_path); found != bytes.end()) {
			order.splice(order.begin(), order, found->second.position);
			return found->second.data;
		}
		auto result = source(a_path);
		if (!digests.contains(a_path)) {
			digests[a_path] = AssetDigest(result);
		}
		if (result.size() <= budget) {
			while (used + result.size() > budget && !order.empty()) {
				const auto last = bytes.find(order.back());
				used -= last->second.data.size();
				bytes.erase(last);
				order.pop_back();
			}
			order.push_front(a_path);
			used += result.size();
			bytes.emplace(a_path, Entry{ result, order.begin() });
		}
		return result;
	}

	std::uint64_t StartupAssets::Digest(const std::string& a_path)
	{
		if (!digests.contains(a_path)) {
			auto data = Read(a_path);
			// A changed warm dependency may need rendering immediately.
			// Move, never copy, large reads into this job only.
			if (demand && data.size() > budget) {
				checked.emplace(a_path, std::move(data));
			}
		}
		return digests.at(a_path);
	}

	StartupIndex::StartupIndex(const std::filesystem::path& a_path, bool a_demand) :
		path(a_path), demand(a_demand)
	{
		std::error_code size;
		const auto length = std::filesystem::file_size(a_path, size);
		journalBytes = size ? 0 : length;
		if (journalBytes > (demand ? DEMAND_FILE : MAX_FILE)) {
			unreadable = 1;
			error = "Index file too large";
			return;
		}
		std::ifstream in(a_path);
		std::string   line;
		while (std::getline(in, line)) {
			try {
				if (line.size() > MAX_LINE) {
					continue;
				}
				detail::JournalLine j;
				if (const auto failed = glz::read<glz::opts{ .null_terminated = false, .error_on_unknown_keys = false }>(j, line)) {
					throw std::runtime_error(glz::format_error(failed, line));
				}
				if (j.version.value_or(0) != JOURNAL_VERSION) {
					continue;
				}
				if (!j.recipe || !j.key || !j.assets) {
					throw std::runtime_error("incomplete entry");
				}
				StartupEntry entry{ *j.key, std::move(*j.assets) };
				if (!entry.key || entry.assets.empty() || entry.assets.size() > MAX_ASSETS) {
					continue;
				}
				if (std::ranges::all_of(entry.assets, [](const auto& a_item) { return valid_asset(a_item.first); })) {
					if (demand) {
						const auto previous = Find(*j.recipe);
						const auto count = indexedAssets - (previous ? previous->assets.size() : 0) + entry.assets.size();
						if (count > DEMAND_ASSETS) {
							++unreadable;
							error = "Thumbnail index memory limit";
							return;
						}
						indexedAssets = count;
					}
					entries[*j.recipe] = std::move(entry);
				}
			} catch (const std::exception& e) {
				++unreadable;
				error = e.what();
			}
		}
		const bool interrupted = EndsMidLine(a_path);
		output.open(a_path, std::ios::app);
		if (output && interrupted) {
			output << '\n';
			journalBytes += 2;
		}
	}

	std::uint64_t StartupIndex::Recipe(const Job& a_job)
	{
		detail::RecipeText recipe{ static_cast<std::uint32_t>(a_job.kind), {}, RENDERER_VERSION };
		for (const auto& m : a_job.models) {
			std::vector<detail::Swap> swaps;
			for (const auto& [name, path] : m.textureSwaps) {
				swaps.emplace_back(name, path);
			}
			recipe.models.emplace_back(m.path, m.diffuse, std::move(swaps), m.mannequin);
		}
		const auto text = detail::json_text(recipe);
		return AssetDigest(std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
	}

	const StartupEntry* StartupIndex::Find(std::uint64_t a_recipe) const
	{
		const auto found = entries.find(a_recipe);
		return found == entries.end() ? nullptr : &found->second;
	}

	void StartupIndex::Remember(std::uint64_t a_recipe, StartupEntry a_entry)
	{
		const auto previous = Find(a_recipe);
		if (demand) {
			const auto count = indexedAssets - (previous ? previous->assets.size() : 0) + a_entry.assets.size();
			if (!output.is_open() || count > DEMAND_ASSETS) {
				return;
			}
			indexedAssets = count;
		}
		if (!previous || previous->key != a_entry.key || previous->assets != a_entry.assets) {
			const auto line = Record(a_recipe, a_entry);
			if (!demand || journalBytes + line.size() + 2 <= DEMAND_FILE) {
				output << line << '\n';
				output.flush();
				journalBytes += line.size() + 2;
			}
		}
		entries[a_recipe] = std::move(a_entry);
	}

	std::unordered_set<std::uint64_t> StartupIndex::Compact(const std::unordered_set<std::uint64_t>& a_keep)
	{
		std::unordered_set<std::uint64_t> dropped;
		std::unordered_set<std::uint64_t> kept;
		for (const auto& [recipe, entry] : entries) {
			(a_keep.contains(recipe) ? kept : dropped).insert(entry.key);
		}
		if (dropped.empty()) {
			return {};
		}
		std::erase_if(entries, [&](const auto& a_item) { return !a_keep.contains(a_item.first); });
		output.close();
		output.open(path, std::ios::trunc);
		for (const auto& [recipe, entry] : entries) {
			output << Record(recipe, entry) << '\n';
		}
		output.close();
		output.open(path, std::ios::app);
		std::erase_if(dropped, [&](std::uint64_t a_key) { return kept.contains(a_key); });
		return dropped;
	}

	std::string StartupIndex::Record(std::uint64_t a_recipe, const StartupEntry& a_entry)
	{
		return detail::json_text(detail::JournalRecord{ a_entry.assets, a_entry.key, a_recipe, JOURNAL_VERSION });
	}

	bool StartupIndex::EndsMidLine(const std::filesystem::path& a_path)
	{
		std::ifstream in(a_path, std::ios::binary | std::ios::ate);
		if (!in || in.tellg() <= 0) {
			return false;
		}
		in.seekg(-1, std::ios::end);
		return in.get() != '\n';
	}
}
