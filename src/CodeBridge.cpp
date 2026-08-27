#include "CodeBridge.h"

#include "ecs/MEcs.h"
#include "CAssetRef.h"
#include "CCode.h"

#include <filesystem>
#include <fstream>
#include <spdlog/spdlog.h>
#include <sstream>

namespace rigkit {
namespace CodeBridge {
namespace {

std::string sliceLines(const std::string& text, int line, int limit) {
	if (line <= 0 && limit <= 0) {
		return text;
	}
	std::istringstream in(text);
	std::string out;
	std::string row;
	int n = 0;
	const int start = line > 0 ? line : 1;
	while (std::getline(in, row)) {
		++n;
		if (n < start) {
			continue;
		}
		if (limit > 0 && (n - start + 1) > limit) {
			break;
		}
		if (!out.empty()) {
			out.push_back('\n');
		}
		out += row;
	}
	return out;
}

std::optional<std::string> readDisk(const std::string& absPath) {
	std::ifstream f(absPath, std::ios::binary);
	if (!f) {
		return std::nullopt;
	}
	std::ostringstream ss;
	ss << f.rdbuf();
	return ss.str();
}

bool writeDisk(const std::string& absPath, const std::string& content) {
	namespace fs = std::filesystem;
	std::error_code ec;
	fs::path p(absPath);
	if (p.has_parent_path()) {
		fs::create_directories(p.parent_path(), ec);
	}
	std::ofstream f(absPath, std::ios::binary | std::ios::trunc);
	if (!f) {
		return false;
	}
	f.write(content.data(), static_cast<std::streamsize>(content.size()));
	return static_cast<bool>(f);
}

std::string languageFromPath(const std::string& absPath) {
	namespace fs = std::filesystem;
	const auto ext = fs::path(absPath).extension().string();
	if (ext == ".py")
		return "python";
	if (ext == ".cpp" || ext == ".cc" || ext == ".cxx" || ext == ".h" || ext == ".hpp")
		return "cpp";
	if (ext == ".json")
		return "json";
	if (ext == ".md")
		return "markdown";
	if (ext == ".svg" || ext == ".xml")
		return "svg";
	if (ext == ".nc" || ext == ".gcode")
		return "gcode";
	return {};
}

} // namespace

std::string normalizePath(const std::string& path) {
	namespace fs = std::filesystem;
	std::error_code ec;
	fs::path p = fs::absolute(fs::path(path), ec);
	if (ec) {
		p = fs::path(path);
	}
	p = p.lexically_normal();
	std::string s = p.string();
#if defined(_WIN32)
	for (char& c : s) {
		if (c == '/') {
			c = '\\';
		} else if (c >= 'A' && c <= 'Z') {
			c = static_cast<char>(c - 'A' + 'a');
		}
	}
#endif
	return s;
}

std::optional<std::string> readText(MEcs& ecs, const std::string& absPath, int line, int limit) {
	const std::string key = normalizePath(absPath);
	auto view = ecs.view<ecs::CCode, ecs::CAssetRef>();
	for (auto e : view) {
		const auto& asset = view.get<ecs::CAssetRef>(e);
		if (asset.path.empty()) {
			continue;
		}
		if (normalizePath(asset.path) == key) {
			return sliceLines(view.get<ecs::CCode>(e).text, line, limit);
		}
	}
	auto disk = readDisk(absPath);
	if (!disk) {
		return std::nullopt;
	}
	return sliceLines(*disk, line, limit);
}

bool writeText(MEcs& ecs, const std::string& absPath, const std::string& content) {
	const std::string key = normalizePath(absPath);
	auto view = ecs.view<ecs::CCode, ecs::CAssetRef>();
	entt::entity found = entt::null;
	for (auto e : view) {
		const auto& asset = view.get<ecs::CAssetRef>(e);
		if (!asset.path.empty() && normalizePath(asset.path) == key) {
			found = e;
			break;
		}
	}

	if (found == entt::null) {
		namespace fs = std::filesystem;
		ecs::CCode code;
		code.name = fs::path(absPath).filename().string();
		code.text = content;
		code.language = languageFromPath(absPath);
		code.dirty = true;
		code.epoch = 1;
		const auto entity = ecs.createEntity(code.name);
		ecs.addComponent(entity, code);
		ecs::CAssetRef asset;
		asset.kind = ecs::CAssetRef::Kind::Other;
		asset.path = absPath;
		ecs.addComponent(entity, asset);
	} else {
		auto& code = ecs.getComponent<ecs::CCode>(found);
		code.text = content;
		code.dirty = true;
		++code.epoch;
	}

	if (!writeDisk(absPath, content)) {
		spdlog::warn("[rigAcp] CCode updated but disk write failed: {}", absPath);
		return false;
	}
	return true;
}

} // namespace CodeBridge
} // namespace rigkit

