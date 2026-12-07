#pragma once

#include <atomic>
#include <functional>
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

/** @brief Outcome of runProcess. */
struct ProcessRunResult {
	bool started = false;	///< False when the executable could not be launched.
	bool timedOut = false;	///< Killed because @p timeoutMs elapsed.
	bool cancelled = false; ///< Killed because the cancel flag was set.
	std::string output;		///< Everything the child wrote (stdout and stderr merged).
};

/**
 * @brief Run a child to completion and capture its output. Blocks the calling thread.
 * @details Usage: call from a worker thread, never from Update/Draw. Polls the child, forwards
 * each new chunk to @p onOutput (worker thread), and kills it on timeout or when
 * @p cancel becomes true. Does not expose the exit code - callers judge success by the
 * artifact they asked for (an output file, a parsed line).
 * @param timeoutMs <= 0 means no timeout.
 * @param cancel Optional flag polled about every 20 ms.
 */
ProcessRunResult runProcess(const std::string& exe, const std::vector<std::string>& args,
							const std::string& cwd = {}, int timeoutMs = 0,
							const std::atomic<bool>* cancel = nullptr,
							const std::function<void(const std::string&)>& onOutput = {},
							const std::vector<std::pair<std::string, std::string>>& env = {});

/**
 * @brief Resolve @p names on PATH (or absolute @p overridePath).
 * @param names Candidate basenames, e.g. {"agent.exe","agent"} on Windows.
 */
bool findBinaryOnPath(std::string& outPath, const std::vector<std::string>& names,
					  const std::string& overridePath = {});

} // namespace rigkit
