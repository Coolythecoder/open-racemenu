// Standalone C++23 test. No game, Direct3D device or SKSE runtime required.
#include "../source/native/previews/include/LatestPreviewWork.h"
#include "../source/native/previews/include/PresetFiles.h"
#include "../source/native/previews/include/PresetSceneCache.h"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <future>
#include <iostream>
#include <stdexcept>

namespace
{
	using namespace openrm::presets;
	using namespace std::chrono_literals;
	namespace fs = std::filesystem;

	void check(bool ok, const char* what)
	{
		if (!ok) {
			throw std::runtime_error(what);
		}
	}

	void retention()
	{
		static_assert(budget::PREFETCH_PATHS == 0);
		static_assert(budget::SCENE_BYTES == 96 * budget::MIB && budget::SCENES == 2);
		static_assert(budget::MATERIAL_BYTES == 48 * budget::MIB && budget::MATERIALS == 64);
		static_assert(budget::MASK_BYTES == 32 * budget::MIB);
		const auto texture = std::make_shared<int>(1);
		MaterialCache<std::shared_ptr<int>> materials;
		materials.Put("empty", {}, 64);
		materials.Put("unknown", texture, 0);
		materials.Put("large", texture, budget::MATERIAL_BYTES + 1);
		check(!materials.Size(), "Invalid or oversized materials were retained");
		for (int i = 0; i < 100; ++i) {
			materials.Put(std::to_string(i), texture, 1024);
		}
		check(materials.Size() == budget::MATERIALS && !materials.Find("0"), "Material entry bound");
		materials.Put("full", texture, budget::MATERIAL_BYTES);
		check(materials.Size() == 1 && materials.Bytes() == budget::MATERIAL_BYTES, "Material byte bound");
		materials.Put("full", texture, 17);
		check(materials.Bytes() == 17, "Replacement double-counted");
		materials.Clear();
		check(!materials.Size() && !materials.Bytes(), "Material cache close");

		SceneCache<int> scenes{ budget::SCENES, budget::SCENE_BYTES };
		const SceneMemory memory{ 8 * budget::MIB, { { texture.get(), 64 * budget::MIB } } };
		for (int i = 0; i < 100; ++i) {
			scenes.Put(std::to_string(i), std::make_shared<int>(i), memory);
		}
		check(scenes.Size() == 2 && scenes.Bytes() == 80 * budget::MIB, "Shared texture accounting");
		auto current = scenes.Find("98");
		scenes.Put("100", std::make_shared<int>(100), memory);
		check(current && !scenes.Find("99") && scenes.Find("98"), "Scene LRU");
		scenes.Put("large", texture, budget::SCENE_BYTES + 1);
		check(!scenes.Find("large"), "Oversized scene retained");
		scenes.Clear();
		check(!scenes.Size() && !scenes.Bytes() && *current == 98, "Live view lost during cache clear");
		SceneCache<int> masks{ 64, budget::MASK_BYTES };
		for (int i = 0; i < 100; ++i) {
			masks.Put(std::to_string(i), texture, budget::MIB);
		}
		check(masks.Size() == 32 && masks.Bytes() == budget::MASK_BYTES, "Tint mask byte bound");
	}

	void cancellation()
	{
		std::atomic<std::uint64_t> serial{ 1 };
		LatestPreviewWork background(serial, true);
		auto idle = std::async(std::launch::async, [&] { return background.Wait(); });
		check(background.Cancel(++serial), "Close rejected");
		if (idle.wait_for(5s) != std::future_status::ready) {
			std::cerr << "Cancellation left worker asleep\n";
			std::abort();
		}
		check(background.Current(idle.get()), "Close epoch stale");
		auto pending = std::make_shared<int>(1);
		std::weak_ptr<int> watch = pending;
		check(background.Post(serial, [pending] { (void)pending; }), "Post failed");
		pending.reset();
		for (int i = 0; i < 100; ++i) {
			check(background.Cancel(++serial), "Cancel failed");
			background.Wake();
		}
		check(!watch.expired(), "Retired work released on caller");
		bool rendered = false;
		check(background.Post(++serial, [&] { rendered = true; }), "New view rejected");
		check(!background.Cancel(serial.load() - 1), "Stale close accepted");
		background.Wake();
		auto next = background.Wait();
		check(background.Current(next) && watch.expired(), "Wrong epoch or retained old work");
		next.run();
		check(rendered, "Cleanup replaced user preview");
		LatestPreviewWork engine(serial);
		check(engine.Post(serial, [] {}) && engine.Cancel(++serial) && !engine.Poll(), "Stale engine closure");
	}

	void tints()
	{
		const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
		const auto root = fs::temp_directory_path() / ("openrm-tint-test-" + std::to_string(unique));
		check(fs::create_directory(root), "Create isolated tint folder");
		GeneratedFiles files(root);
		check(!files.Remember("../bad"), "Accepted unsafe stem");
		auto active = files.Remember("preset-1-1");
		const auto held = root / "preset-1-1-tint.dds";
		check(active && !files.Remember("preset-1-1"), "Reused an active filename");
		std::ofstream(held) << "tint";
		for (int i = 2; i < 102; ++i) {
			auto pending = files.Remember("preset-1-" + std::to_string(i));
			check(bool(pending), "Temporary tint slot leaked");
			const auto path = root / (*pending + "-tint.dds");
			std::ofstream(path) << "tint";
			files.Collect();
			check(fs::exists(held) && fs::exists(path), "Removed an active or in-flight tint");
			pending.reset();
			files.Collect();
			check(!fs::exists(path), "Cancelled tint not released");
		}
		auto second = files.Remember("preset-2-2");
		auto third = files.Remember("preset-2-3");
		check(second && third && !files.Remember("preset-2-4"), "Temporary tint count not bounded");
		active.reset();
		files.Collect();
		check(!fs::exists(held) && fs::remove(root), "Released actor left a tint on disk");
	}
}

int main()
{
	retention();
	cancellation();
	tints();
	std::cout << "Preset memory limits, cancellation, wakeup and tint leases passed\n";
}
