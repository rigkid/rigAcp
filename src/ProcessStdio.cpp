#include "ProcessStdio.h"

#include <chrono>
#include <filesystem>
#include <map>
#include <spdlog/spdlog.h>
#include <thread>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace rigkit {
namespace {

std::string quoteArgWin(const std::string& arg) {
	if (arg.find_first_of(" \t\"") == std::string::npos) {
		return arg;
	}
	std::string out = "\"";
	for (char c : arg) {
		if (c == '"') {
			out += "\\\"";
		} else {
			out += c;
		}
	}
	out += '"';
	return out;
}

#if defined(_WIN32)
/** @brief Full environment block for CreateProcess (null-separated, double-null end). */
std::string buildEnvBlockWin(const std::vector<std::pair<std::string, std::string>>& extra) {
	std::map<std::string, std::string> env;
	LPCH block = GetEnvironmentStringsA();
	if (block) {
		for (LPCSTR p = block; *p;) {
			std::string entry = p;
			p += entry.size() + 1;
			const auto eq = entry.find('=');
			if (eq == std::string::npos || eq == 0) {
				continue;
			}
			env[entry.substr(0, eq)] = entry.substr(eq + 1);
		}
		FreeEnvironmentStringsA(block);
	}
	for (const auto& [k, v] : extra) {
		if (!k.empty()) {
			env[k] = v;
		}
	}
	std::string out;
	for (const auto& [k, v] : env) {
		out += k;
		out.push_back('=');
		out += v;
		out.push_back('\0');
	}
	out.push_back('\0');
	return out;
}
#endif

} // namespace

ProcessStdio::~ProcessStdio() {
	stop();
}

ProcessRunResult runProcess(const std::string& exe, const std::vector<std::string>& args,
							const std::string& cwd, int timeoutMs, const std::atomic<bool>* cancel,
							const std::function<void(const std::string&)>& onOutput,
							const std::vector<std::pair<std::string, std::string>>& env) {
	ProcessRunResult result;
	ProcessStdio proc;
	if (!proc.start(exe, args, cwd, env)) {
		return result;
	}
	result.started = true;

	const auto begin = std::chrono::steady_clock::now();
	auto drain = [&]() {
		std::string chunk;
		proc.readAvailable(chunk);
		if (!chunk.empty()) {
			result.output += chunk;
			if (onOutput) {
				onOutput(chunk);
			}
		}
	};
	while (proc.running()) {
		drain();
		if (cancel && cancel->load()) {
			result.cancelled = true;
			break;
		}
		if (timeoutMs > 0 &&
			std::chrono::steady_clock::now() - begin > std::chrono::milliseconds(timeoutMs)) {
			result.timedOut = true;
			break;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
	}
	// Output written just before the child exited: a fully buffered stdout is flushed at exit, so
	// settle once and read again rather than trusting the first empty peek.
	drain();
	if (!result.cancelled && !result.timedOut) {
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
		drain();
	}
	proc.stop();
	return result;
}

#if defined(_WIN32)

bool ProcessStdio::start(const std::string& exe, const std::vector<std::string>& args,
						 const std::string& cwd,
						 const std::vector<std::pair<std::string, std::string>>& env) {
	stop();

	SECURITY_ATTRIBUTES sa{};
	sa.nLength = sizeof(sa);
	sa.bInheritHandle = TRUE;

	HANDLE stdinRead = nullptr;
	HANDLE stdinWrite = nullptr;
	HANDLE stdoutRead = nullptr;
	HANDLE stdoutWrite = nullptr;

	if (!CreatePipe(&stdinRead, &stdinWrite, &sa, 0) ||
		!CreatePipe(&stdoutRead, &stdoutWrite, &sa, 0)) {
		spdlog::error("[rigAcp] CreatePipe failed");
		return false;
	}
	SetHandleInformation(stdinWrite, HANDLE_FLAG_INHERIT, 0);
	SetHandleInformation(stdoutRead, HANDLE_FLAG_INHERIT, 0);

	std::string cmd = quoteArgWin(exe);
	for (const auto& a : args) {
		cmd.push_back(' ');
		cmd += quoteArgWin(a);
	}

	STARTUPINFOA si{};
	si.cb = sizeof(si);
	si.dwFlags = STARTF_USESTDHANDLES;
	si.hStdInput = stdinRead;
	si.hStdOutput = stdoutWrite;
	si.hStdError = stdoutWrite;

	PROCESS_INFORMATION pi{};
	std::vector<char> cmdline(cmd.begin(), cmd.end());
	cmdline.push_back('\0');

	std::string envBlock;
	LPVOID envPtr = nullptr;
	if (!env.empty()) {
		envBlock = buildEnvBlockWin(env);
		envPtr = envBlock.data();
	}

	const char* cwdPtr = cwd.empty() ? nullptr : cwd.c_str();
	BOOL ok = CreateProcessA(nullptr, cmdline.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
							 envPtr, cwdPtr, &si, &pi);
	CloseHandle(stdinRead);
	CloseHandle(stdoutWrite);

	if (!ok) {
		spdlog::error("[rigAcp] CreateProcess failed ({})", GetLastError());
		CloseHandle(stdinWrite);
		CloseHandle(stdoutRead);
		return false;
	}

	CloseHandle(pi.hThread);
	m_process = pi.hProcess;
	m_stdinWrite = stdinWrite;
	m_stdoutRead = stdoutRead;
	return true;
}

bool ProcessStdio::running() const {
	if (!m_process) {
		return false;
	}
	DWORD code = 0;
	if (!GetExitCodeProcess(static_cast<HANDLE>(m_process), &code)) {
		return false;
	}
	return code == STILL_ACTIVE;
}

bool ProcessStdio::writeAll(const std::string& bytes) {
	if (!m_stdinWrite || bytes.empty()) {
		return !bytes.empty() || m_stdinWrite != nullptr;
	}
	size_t off = 0;
	while (off < bytes.size()) {
		DWORD written = 0;
		if (!WriteFile(static_cast<HANDLE>(m_stdinWrite), bytes.data() + off,
					   static_cast<DWORD>(bytes.size() - off), &written, nullptr)) {
			return false;
		}
		off += written;
	}
	return true;
}

void ProcessStdio::readAvailable(std::string& out) {
	if (!m_stdoutRead) {
		return;
	}
	for (;;) {
		DWORD avail = 0;
		if (!PeekNamedPipe(static_cast<HANDLE>(m_stdoutRead), nullptr, 0, nullptr, &avail,
						   nullptr) ||
			avail == 0) {
			break;
		}
		std::string buf(avail, '\0');
		DWORD got = 0;
		if (!ReadFile(static_cast<HANDLE>(m_stdoutRead), buf.data(), avail, &got, nullptr) ||
			got == 0) {
			break;
		}
		out.append(buf.data(), got);
	}
}

void ProcessStdio::stop() {
	if (m_stdinWrite) {
		CloseHandle(static_cast<HANDLE>(m_stdinWrite));
		m_stdinWrite = nullptr;
	}
	if (m_process) {
		if (running()) {
			TerminateProcess(static_cast<HANDLE>(m_process), 1);
			WaitForSingleObject(static_cast<HANDLE>(m_process), 2000);
		}
		CloseHandle(static_cast<HANDLE>(m_process));
		m_process = nullptr;
	}
	if (m_stdoutRead) {
		CloseHandle(static_cast<HANDLE>(m_stdoutRead));
		m_stdoutRead = nullptr;
	}
}

bool findBinaryOnPath(std::string& outPath, const std::vector<std::string>& names,
					  const std::string& overridePath) {
	namespace fs = std::filesystem;
	if (!overridePath.empty()) {
		std::error_code ec;
		if (fs::exists(overridePath, ec)) {
			outPath = overridePath;
			return true;
		}
		return false;
	}

	for (const auto& name : names) {
		char buf[MAX_PATH]{};
		DWORD n = SearchPathA(nullptr, name.c_str(), nullptr, MAX_PATH, buf, nullptr);
		if (n > 0 && n < MAX_PATH) {
			outPath.assign(buf, n);
			return true;
		}
	}
	return false;
}

#else // POSIX

bool ProcessStdio::start(const std::string& exe, const std::vector<std::string>& args,
						 const std::string& cwd,
						 const std::vector<std::pair<std::string, std::string>>& env) {
	stop();

	int inPipe[2] = {-1, -1};
	int outPipe[2] = {-1, -1};
	if (pipe(inPipe) != 0 || pipe(outPipe) != 0) {
		spdlog::error("[rigAcp] pipe failed");
		return false;
	}

	pid_t pid = fork();
	if (pid < 0) {
		spdlog::error("[rigAcp] fork failed");
		close(inPipe[0]);
		close(inPipe[1]);
		close(outPipe[0]);
		close(outPipe[1]);
		return false;
	}

	if (pid == 0) {
		dup2(inPipe[0], STDIN_FILENO);
		dup2(outPipe[1], STDOUT_FILENO);
		dup2(outPipe[1], STDERR_FILENO);
		close(inPipe[0]);
		close(inPipe[1]);
		close(outPipe[0]);
		close(outPipe[1]);
		if (!cwd.empty()) {
			chdir(cwd.c_str());
		}
		for (const auto& [k, v] : env) {
			if (!k.empty()) {
				setenv(k.c_str(), v.c_str(), 1);
			}
		}
		std::vector<char*> argv;
		argv.push_back(const_cast<char*>(exe.c_str()));
		for (const auto& a : args) {
			argv.push_back(const_cast<char*>(a.c_str()));
		}
		argv.push_back(nullptr);
		execvp(exe.c_str(), argv.data());
		_exit(127);
	}

	close(inPipe[0]);
	close(outPipe[1]);
	fcntl(inPipe[1], F_SETFL, O_NONBLOCK);
	fcntl(outPipe[0], F_SETFL, O_NONBLOCK);
	m_pid = static_cast<int>(pid);
	m_stdinWrite = inPipe[1];
	m_stdoutRead = outPipe[0];
	return true;
}

bool ProcessStdio::running() const {
	if (m_pid <= 0) {
		return false;
	}
	int status = 0;
	pid_t r = waitpid(m_pid, &status, WNOHANG);
	if (r == 0) {
		return true;
	}
	m_pid = -1;
	return false;
}

bool ProcessStdio::writeAll(const std::string& bytes) {
	if (m_stdinWrite < 0) {
		return false;
	}
	size_t off = 0;
	int spins = 0;
	while (off < bytes.size()) {
		ssize_t n = ::write(m_stdinWrite, bytes.data() + off, bytes.size() - off);
		if (n < 0) {
			if (errno == EAGAIN || errno == EWOULDBLOCK) {
				if (++spins > 2000) {
					return false;
				}
				usleep(1000);
				continue;
			}
			return false;
		}
		spins = 0;
		off += static_cast<size_t>(n);
	}
	return true;
}

void ProcessStdio::readAvailable(std::string& out) {
	if (m_stdoutRead < 0) {
		return;
	}
	char buf[4096];
	for (;;) {
		ssize_t n = ::read(m_stdoutRead, buf, sizeof(buf));
		if (n > 0) {
			out.append(buf, static_cast<size_t>(n));
			continue;
		}
		break;
	}
}

void ProcessStdio::stop() {
	if (m_stdinWrite >= 0) {
		close(m_stdinWrite);
		m_stdinWrite = -1;
	}
	if (m_pid > 0) {
		if (running()) {
			kill(m_pid, SIGTERM);
			for (int i = 0; i < 20 && running(); ++i) {
				usleep(50 * 1000);
			}
			if (running()) {
				kill(m_pid, SIGKILL);
				waitpid(m_pid, nullptr, 0);
			}
		}
		m_pid = -1;
	}
	if (m_stdoutRead >= 0) {
		close(m_stdoutRead);
		m_stdoutRead = -1;
	}
}

bool findBinaryOnPath(std::string& outPath, const std::vector<std::string>& names,
					  const std::string& overridePath) {
	namespace fs = std::filesystem;
	if (!overridePath.empty()) {
		std::error_code ec;
		if (fs::exists(overridePath, ec) && fs::is_regular_file(overridePath, ec)) {
			outPath = overridePath;
			return true;
		}
		return false;
	}

	const char* pathEnv = getenv("PATH");
	if (!pathEnv) {
		return false;
	}
	std::string path = pathEnv;
	size_t start = 0;
	while (start <= path.size()) {
		size_t end = path.find(':', start);
		if (end == std::string::npos) {
			end = path.size();
		}
		std::string dir = path.substr(start, end - start);
		start = end + 1;
		if (dir.empty()) {
			continue;
		}
		for (const auto& name : names) {
			fs::path candidate = fs::path(dir) / name;
			std::error_code ec;
			if (fs::exists(candidate, ec) && fs::is_regular_file(candidate, ec)) {
				outPath = candidate.string();
				return true;
			}
		}
		if (end == path.size()) {
			break;
		}
	}
	return false;
}

#endif

} // namespace rigkit
