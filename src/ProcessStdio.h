#pragma once

#include <string>
#include <vector>

namespace rigkit {

/**
 * @brief Child process with stdin/stdout pipes for NDJSON ACP.
 * @details Handles stay in this type - never in portable ECS components.
 */
class ProcessStdio {
  public:
	ProcessStdio() = default;
	~ProcessStdio();

	ProcessStdio(const ProcessStdio&) = delete;
	ProcessStdio& operator=(const ProcessStdio&) = delete;

	/**
	 * @brief Spawn @p exe with @p args; optional working directory and env overrides.
	 * @param env Extra/override environment entries (merged onto the current process env).
	 * @return false if the process could not be started.
	 */
	bool start(const std::string& exe, const std::vector<std::string>& args,
			   const std::string& cwd = {},
			   const std::vector<std::pair<std::string, std::string>>& env = {});

	/** @brief True while the child is running. */
	bool running() const;

	/** @brief Write bytes to child stdin. */
	bool writeAll(const std::string& bytes);

	/** @brief Non-blocking read of available stdout into @p out. */
	void readAvailable(std::string& out);

	/** @brief Ask the child to exit; wait briefly, then force-kill if needed. */
	void stop();

  private:
#if defined(_WIN32)
	void* m_process = nullptr; ///< HANDLE
	void* m_stdinWrite = nullptr;
	void* m_stdoutRead = nullptr;
#else
	mutable int m_pid = -1; ///< Cleared when waitpid reaps (running() is const).
	int m_stdinWrite = -1;
	int m_stdoutRead = -1;
#endif
};

/**
 * @brief Resolve @p names on PATH (or absolute @p overridePath).
 * @param names Candidate basenames, e.g. {"agent.exe","agent"} on Windows.
 */
bool findBinaryOnPath(std::string& outPath, const std::vector<std::string>& names,
					  const std::string& overridePath = {});

} // namespace rigkit
