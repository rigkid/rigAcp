#pragma once

#include <deque>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/json.h"
#include "ProcessStdio.h"

namespace rigkit {

class MEcs;

/** @brief One line for host UIs that mirror ACP session traffic. */
struct AcpTranscriptLine {
	enum class Kind { System, User, Agent, Thought, Tool, Error };
	Kind kind = Kind::System;
	std::string text;
};

/** @brief Pending ACP `session/request_permission` for host UI. */
struct AcpPermissionRequest {
	int id = 0;
	std::string title;
	std::vector<std::pair<std::string, std::string>> options; ///< optionId, name
};

/** @brief One choice on an ACP `select` config option (e.g. a model id). */
struct AcpConfigChoice {
	std::string value;
	std::string name;
};

/** @brief ACP session config option - agents may advertise `model` after session/new. */
struct AcpConfigOption {
	std::string id;
	std::string name;
	std::string currentValue;
	std::vector<AcpConfigChoice> choices;
};

/**
 * @brief Minimal ACP JSON-RPC client over stdio.
 * @details Advertise fs read/write; route those to CodeBridge. Permission
 * requests are queued for the UI (auto-allow reads when option kinds allow).
 * Launch any ACP agent binary via `setLaunch`.
 */
class AcpClient {
  public:
	using TranscriptFn = std::function<void(const AcpTranscriptLine&)>;

	struct Launch {
		std::string exe;
		std::vector<std::string> args;
		std::string cwd;
		std::string clientName = "rigAcp";
		std::string clientVersion = "0.1.0";
		/// Extra/override env for the child (e.g. API keys). Merged onto current env.
		std::vector<std::pair<std::string, std::string>> env;
	};

	AcpClient() = default;
	~AcpClient();

	void setEcs(MEcs* ecs) { m_ecs = ecs; }
	void setOnTranscript(TranscriptFn fn) { m_onTranscript = std::move(fn); }
	void setLaunch(Launch launch) { m_launch = std::move(launch); }
	const Launch& launch() const { return m_launch; }

	bool connected() const { return m_proc.running() && m_initialized && !m_sessionId.empty(); }
	bool busy() const { return m_promptInFlight; }
	const std::string& sessionId() const { return m_sessionId; }
	const std::string& lastError() const { return m_lastError; }

	/** @brief Spawn the configured agent, initialize, open a session. */
	bool start();

	/** @brief Tear down process and session state. */
	void stop();

	/** @brief Drain stdout, handle agent to client requests. Call from Update. */
	void poll();

	/** @brief Send user text as `session/prompt`. */
	bool prompt(const std::string& text);

	/** @brief Cancel the current turn. */
	void cancel();

	std::deque<AcpPermissionRequest>& pendingPermissions() { return m_permissions; }

	/** @brief Reply to a permission request (UI). */
	void answerPermission(int id, const std::string& optionId, bool cancelled = false);

	/** @brief Session config options from `config_option_update` / session results. */
	const std::vector<AcpConfigOption>& configOptions() const { return m_configOptions; }

	/** @brief `session/set_config_option` (e.g. id `model`). */
	bool setConfigOption(const std::string& configId, const std::string& value);

  private:
	/** @brief Reject fs paths outside launch cwd (normalized prefix). */
	bool pathAllowed(const std::string& absPath) const;

	int nextId();
	bool sendRaw(const json& msg);
	bool sendRequest(const std::string& method, json params, int* outId = nullptr);
	void sendNotification(const std::string& method, json params);
	void sendResponse(int id, json result);
	void sendError(int id, int code, const std::string& message);

	void handleLine(const std::string& line);
	void handleAgentRequest(int id, const std::string& method, const json& params);
	void handleNotification(const std::string& method, const json& params);
	void handleResponse(int id, const json& msg);

	void emit(AcpTranscriptLine::Kind kind, const std::string& text);
	void applyConfigOptions(const json& arr);

	ProcessStdio m_proc;
	MEcs* m_ecs = nullptr;
	TranscriptFn m_onTranscript;
	Launch m_launch;
	std::string m_sessionId;
	std::string m_lastError;
	std::string m_readBuf;

	int m_nextId = 1;
	bool m_initialized = false;
	bool m_promptInFlight = false;
	int m_initId = -1;
	int m_sessionNewId = -1;
	int m_promptId = -1;

	std::unordered_map<int, std::string> m_pendingMethods;
	std::deque<AcpPermissionRequest> m_permissions;
	std::vector<AcpConfigOption> m_configOptions;
};

} // namespace rigkit

