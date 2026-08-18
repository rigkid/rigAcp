#pragma once

#include <optional>
#include <string>

namespace rigkit {

class MEcs;

/**
 * @brief Map ACP fs read/write onto `CCode` buffers (+ disk).
 * @details Prefer unsaved `CCode::text` when a composed `CAssetRef` path matches.
 * Writes update the buffer, bump `epoch`, and persist to disk when writable.
 */
namespace CodeBridge {

/** @brief Normalize for comparison (absolute, preferred separators). */
std::string normalizePath(const std::string& path);

/**
 * @brief Read text for an absolute path.
 * @param line 1-based start line (0 = from start); @p limit 0 = rest of file.
 */
std::optional<std::string> readText(MEcs& ecs, const std::string& absPath, int line = 0,
									int limit = 0);

/**
 * @brief Write full file content; create/update matching `CCode` and bump epoch.
 * @return false on I/O failure.
 */
bool writeText(MEcs& ecs, const std::string& absPath, const std::string& content);

} // namespace CodeBridge
} // namespace rigkit
