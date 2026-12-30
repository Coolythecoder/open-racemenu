#pragma once

#include <algorithm>
#include <deque>
#include <filesystem>
#include <memory>
#include <ranges>
#include <string>

namespace openrm::presets
{
	class GeneratedFiles
	{
	public:
		explicit GeneratedFiles(std::filesystem::path a_folder) : directory(std::move(a_folder)) {}

		// Only the worker touches disk. A request and the isolated preview
		// actor keep a lease until neither can read the corresponding tint.
		using Lease = std::shared_ptr<const std::string>;
		static constexpr std::size_t LIMIT = 3;

		[[nodiscard]] Lease Remember(const std::string& a_name)
		{
			Collect();
			if (!ValidStem(a_name) || names.size() >= LIMIT ||
			    std::ranges::any_of(names, [&](const Entry& item) { return item.name == a_name; })) {
				return {};
			}
			auto lease = std::make_shared<const std::string>(a_name);
			names.push_back({ a_name, lease });
			return lease;
		}

		void Collect()
		{
			std::erase_if(names, [&](const Entry& item) {
				if (!item.lease.expired()) {
					return false;
				}
				return Remove(item.name);
			});
		}

		void CleanPreviousSessions()
		{
			std::error_code error;
			for (std::filesystem::directory_iterator it(directory, error), end; !error && it != end; it.increment(error)) {
				const auto path = it->path();
				if (path.extension() != L".dds") {
					continue;
				}
				auto stem = path.stem().string();
				if (stem.ends_with("-tint")) {
					stem.resize(stem.size() - 5);
				}
				if (ValidStem(stem)) {
					std::filesystem::remove(path, error);
				}
			}
		}

	private:
		struct Entry
		{
			std::string                      name;
			std::weak_ptr<const std::string> lease;
		};

		[[nodiscard]] static bool ValidStem(const std::string& a_name)
		{
			return a_name.starts_with("preset-") && a_name.size() > 7 &&
			       std::ranges::all_of(a_name | std::views::drop(7), [](char a_c) { return (a_c >= '0' && a_c <= '9') || a_c == '-'; });
		}

		bool Remove(const std::string& a_name)
		{
			// A scanner or the game can still have a file open. Keep its
			// place in the budget and retry on the next worker wake.
			std::error_code error;
			std::filesystem::remove(directory / (a_name + ".dds"), error);
			if (error) {
				return false;
			}
			std::filesystem::remove(directory / (a_name + "-tint.dds"), error);
			return !error;
		}

		// members
		std::filesystem::path directory;
		std::deque<Entry>     names;
	};
}
