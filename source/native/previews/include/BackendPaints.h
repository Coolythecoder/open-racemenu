// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "orm/Client.h"
#include <cmath>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace openrm::backend
{
	inline bool PaintKind(double value)
	{
		return std::isfinite(value) && std::floor(value) == value &&
		       ((value >= 0 && value <= 14 && value != 6) || (value >= 256 && value <= 259));
	}

	// A visit borrows strings only during the callback. Return owned values
	// before crossing into Flash. Re-evaluate race and sex on every opening.
	inline std::vector<std::string> Paints(orm::api::Client client, double kind, std::uint32_t race, int sex)
	{
		if (!PaintKind(kind)) return {};
		auto* library = client.get<orm::api::PaintCatalog>();
		if (!library) return {};
		struct Snapshot
		{
			std::uint32_t kind;
			std::uint32_t race;
			int sex;
			std::vector<std::string> rows;
			bool failed;
		} snapshot{ static_cast<std::uint32_t>(kind), race, sex, {}, false };

		// The editor already collects paint registrations. Request() is only
		// for discovery outside the editor and must never run in a GFx callback.
		const bool visited = library->Visit(&snapshot, [](void* context, const orm::api::PaintEntry* row) noexcept {
			auto& out = *static_cast<Snapshot*>(context);
			if (!row || row->kind != out.kind || !row->sourceFormID || !row->textures ||
			    !*row->textures || !row->name || !*row->name) return true;
			if (row->sex == -1) {
				if (row->tintIndex != -1 || (row->kind < 256 && row->kind != 7)) return true;
			} else if (row->kind >= 256 || row->sourceFormID != out.race || row->sex != out.sex ||
			           (out.sex != 0 && out.sex != 1) || row->tintIndex < 0) {
				return true;
			}
			try {
				const std::string_view name(row->name), textures(row->textures);
				if (name.size() > 1024 || name.contains(";;") || textures.size() > 8200 ||
				    textures.contains(";;") || (row->kind < 256 && textures.contains('|'))) return true;
				out.rows.emplace_back(std::string(name).append(";;").append(textures));
				return out.rows.size() < 32768;
			} catch (...) {
				out.failed = true;
				return false;
			}
		});
		if (!visited || snapshot.failed) return {};
		return std::move(snapshot.rows);
	}
}
