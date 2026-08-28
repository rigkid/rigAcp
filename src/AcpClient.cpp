#include "AcpClient.h"

#include <spdlog/spdlog.h>
#include "CodeBridge.h"

namespace rigkit {

AcpClient::~AcpClient() {
	stop();
}

void AcpClient::emit(AcpTranscriptLine::Kind kind, const std::string& text) {
	if (!m_onTranscript || text.empty()) {
		return;
	}
	AcpTranscriptLine line;
	line.kind = kind;
	line.text = text;
	m_onTranscript(line);
}

int AcpClient::nextId() {
	return m_nextId++;
}

bool AcpClient::sendRaw(const json& msg) {
	std::string line = msg.dump();
	line.push_back('\n');
	if (!m_proc.writeAll(line)) {
		m_lastError = "failed to write to agent stdin";
		return false;
	}
	return true;
}

bool AcpClient::sendRequest(const std::string& method, json params, int* outId) {
	const int id = nextId();
	if (outId) {
		*outId = id;
	}
	m_pendingMethods[id] = method;
	json msg = {{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", std::move(params)}};
	return sendRaw(msg);
}

void AcpClient::sendNotification(const std::string& method, json params) {
	json msg = {{"jsonrpc", "2.0"}, {"method", method}, {"params", std::move(params)}};
	sendRaw(msg);
}

void AcpClient::sendResponse(int id, json result) {
	json msg = {{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(result)}};
	sendRaw(msg);
}

void AcpClient::sendError(int id, int code, const std::string& message) {
	json msg = {{"jsonrpc", "2.0"},
				{"id", id},
				{"error", {{"code", code}, {"message", message}}}};
	sendRaw(msg);
}

bool AcpClient::start() {
	stop();
	m_lastError.clear();

	if (m_launch.exe.empty()) {
		m_lastError = "agent executable path empty";
		return false;
	}
	if (m_launch.cwd.empty()) {
		m_lastError = "workspace cwd empty";
		return false;
	}

	if (!m_proc.start(m_launch.exe, m_launch.args, m_launch.cwd, m_launch.env)) {
		m_lastError = "failed to spawn ACP agent";
		emit(AcpTranscriptLine::Kind::Error, m_lastError);
		return false;
	}

	emit(AcpTranscriptLine::Kind::System, "Starting ACP...");

	json caps = {{"fs", {{"readTextFile", true}, {"writeTextFile", true}}}};
	json params = {{"protocolVersion", 1},
				   {"clientCapabilities", caps},
				   {"clientInfo",
					{{"name", m_launch.clientName}, {"version", m_launch.clientVersion}}}};
	if (!sendRequest("initialize", std::move(params), &m_initId)) {
		stop();
		return false;
	}
	return true;
}

void AcpClient::stop() {
	if (m_promptInFlight && !m_sessionId.empty()) {
		cancel();
	}
	while (!m_permissions.empty()) {
		answerPermission(m_permissions.front().id, {}, true);
	}
	m_proc.stop();
	m_initialized = false;
	m_promptInFlight = false;
	m_sessionId.clear();
	m_readBuf.clear();
	m_pendingMethods.clear();
	m_configOptions.clear();
	m_initId = -1;
	m_sessionNewId = -1;
	m_promptId = -1;
}

void AcpClient::poll() {
	if (!m_proc.running()) {
		if (m_initialized || m_initId >= 0) {
			emit(AcpTranscriptLine::Kind::Error, "ACP agent process exited");
			m_initialized = false;
			m_sessionId.clear();
			m_promptInFlight = false;
			m_initId = -1;
		}
		return;
	}

	std::string chunk;
	m_proc.readAvailable(chunk);
	if (!chunk.empty()) {
		m_readBuf += chunk;
	}

	for (;;) {
		const auto nl = m_readBuf.find('\n');
		if (nl == std::string::npos) {
			break;
		}
		std::string line = m_readBuf.substr(0, nl);
		m_readBuf.erase(0, nl + 1);
		if (!line.empty() && line.back() == '\r') {
			line.pop_back();
		}
		if (!line.empty()) {
			handleLine(line);
		}
	}
}

void AcpClient::handleLine(const std::string& line) {
	if (line.empty() || line.front() != '{') {
		spdlog::debug("[rigAcp] non-JSON line: {}", line.substr(0, 160));
		return;
	}
	json msg;
	try {
		msg = json::parse(line);
	} catch (const std::exception& e) {
		spdlog::warn("[rigAcp] bad JSON from agent: {} ({})", e.what(), line.substr(0, 120));
		return;
	}

	if (msg.contains("method") && msg.contains("id") && !msg.contains("result") &&
		!msg.contains("error")) {
		handleAgentRequest(msg["id"].get<int>(), msg.value("method", ""),
						   msg.value("params", json::object()));
		return;
	}
	if (msg.contains("method") && !msg.contains("id")) {
		handleNotification(msg.value("method", ""), msg.value("params", json::object()));
		return;
	}
	if (msg.contains("id")) {
		handleResponse(msg["id"].get<int>(), msg);
	}
}

void AcpClient::handleAgentRequest(int id, const std::string& method, const json& params) {
	if (method == "fs/read_text_file") {
		if (!m_ecs) {
			sendError(id, -32000, "no ECS");
			return;
		}
		const std::string path = params.value("path", "");
		if (!pathAllowed(path)) {
			sendError(id, -32003, "path outside workspace: " + path);
			return;
		}
		const int line = params.value("line", 0);
		const int limit = params.value("limit", 0);
		auto content = CodeBridge::readText(*m_ecs, path, line, limit);
		if (!content) {
			sendError(id, -32001, "file not found: " + path);
			return;
		}
		sendResponse(id, {{"content", *content}});
		return;
	}

	if (method == "fs/write_text_file") {
		if (!m_ecs) {
			sendError(id, -32000, "no ECS");
			return;
		}
		const std::string path = params.value("path", "");
		if (!pathAllowed(path)) {
			sendError(id, -32003, "path outside workspace: " + path);
			return;
		}
		const std::string content = params.value("content", "");
		if (!CodeBridge::writeText(*m_ecs, path, content)) {
			sendError(id, -32002, "write failed: " + path);
			return;
		}
		emit(AcpTranscriptLine::Kind::Tool, "Wrote " + path);
		sendResponse(id, nullptr);
		return;
	}

	if (method == "session/request_permission") {
		AcpPermissionRequest req;
		req.id = id;
		if (params.contains("toolCall") && params["toolCall"].is_object()) {
			req.title = params["toolCall"].value("title", "Tool permission");
			if (req.title.empty()) {
				req.title = params["toolCall"].value("toolCallId", "permission");
			}
		} else {
			req.title = "Permission request";
		}
		if (params.contains("options") && params["options"].is_array()) {
			for (const auto& opt : params["options"]) {
				req.options.emplace_back(opt.value("optionId", ""), opt.value("name", "Option"));
			}
		}
		bool autoAllowed = false;
		if (params.contains("toolCall") && params["toolCall"].is_object()) {
			const std::string kind = params["toolCall"].value("kind", "");
			if (kind == "read" || kind == "search" || kind == "think") {
				for (const auto& [optId, name] : req.options) {
					(void)name;
					if (optId.find("allow") != std::string::npos) {
						answerPermission(id, optId, false);
						autoAllowed = true;
						break;
					}
				}
			}
		}
		if (!autoAllowed) {
			m_permissions.push_back(std::move(req));
		}
		return;
	}

	spdlog::warn("[rigAcp] unsupported agent request: {}", method);
	sendError(id, -32601, "method not found: " + method);
}

void AcpClient::handleNotification(const std::string& method, const json& params) {
	if (method != "session/update") {
		return;
	}
	if (!params.contains("update") || !params["update"].is_object()) {
		return;
	}
	const json& update = params["update"];
	const std::string kind = update.value("sessionUpdate", "");

	if (kind == "agent_message_chunk" || kind == "agent_thought_chunk" ||
		kind == "user_message_chunk") {
		AcpTranscriptLine::Kind lineKind = AcpTranscriptLine::Kind::Agent;
		if (kind == "agent_thought_chunk") {
			lineKind = AcpTranscriptLine::Kind::Thought;
		} else if (kind == "user_message_chunk") {
			lineKind = AcpTranscriptLine::Kind::User;
		}
		if (update.contains("content")) {
			const json& content = update["content"];
			if (content.is_object() && content.value("type", "") == "text") {
				emit(lineKind, content.value("text", ""));
			}
		}
		return;
	}

	if (kind == "tool_call") {
		std::string title = update.value("title", "tool");
		emit(AcpTranscriptLine::Kind::Tool, "Tool: " + title);
		return;
	}
	if (kind == "tool_call_update") {
		const std::string status = update.value("status", "");
		if (status == "completed" || status == "failed") {
			emit(AcpTranscriptLine::Kind::Tool, "Tool " + status);
		}
		return;
	}

	if (kind == "config_option_update" && update.contains("configOptions")) {
		applyConfigOptions(update["configOptions"]);
	}
}

void AcpClient::handleResponse(int id, const json& msg) {
	const std::string method = m_pendingMethods.count(id) ? m_pendingMethods[id] : "";
	m_pendingMethods.erase(id);

	if (msg.contains("error")) {
		std::string err = msg["error"].value("message", "error");
		m_lastError = err;
		emit(AcpTranscriptLine::Kind::Error, err);
		if (id == m_promptId) {
			m_promptInFlight = false;
			m_promptId = -1;
		}
		if (id == m_initId || id == m_sessionNewId) {
			stop();
		}
		return;
	}

	const json result = msg.value("result", json{});

	if (id == m_initId) {
		m_initId = -1;
		m_initialized = true;
		emit(AcpTranscriptLine::Kind::System, "ACP initialized");
		if (result.is_object() && result.contains("authMethods") &&
			result["authMethods"].is_array() && !result["authMethods"].empty()) {
			emit(AcpTranscriptLine::Kind::System,
				 "Agent advertised auth methods. Complete the agent's login, then restart "
				 "the session.");
		}
		json newParams = {{"cwd", m_launch.cwd}, {"mcpServers", json::array()}};
		if (!sendRequest("session/new", std::move(newParams), &m_sessionNewId)) {
			stop();
		}
		return;
	}

	if (id == m_sessionNewId) {
		m_sessionNewId = -1;
		if (result.is_object() && result.contains("sessionId")) {
			m_sessionId = result["sessionId"].get<std::string>();
		} else if (result.is_string()) {
			m_sessionId = result.get<std::string>();
		}
		if (m_sessionId.empty()) {
			m_lastError = "session/new returned no sessionId";
			emit(AcpTranscriptLine::Kind::Error, m_lastError);
			stop();
			return;
		}
		if (result.is_object() && result.contains("configOptions")) {
			applyConfigOptions(result["configOptions"]);
		}
		emit(AcpTranscriptLine::Kind::System, "Session ready");
		return;
	}

	if (method == "session/set_config_option") {
		if (result.is_object() && result.contains("configOptions")) {
			applyConfigOptions(result["configOptions"]);
		}
		return;
	}

	if (id == m_promptId) {
		m_promptInFlight = false;
		m_promptId = -1;
		const std::string stop = result.is_object() ? result.value("stopReason", "end_turn")
													: std::string("end_turn");
		std::string metaError;
		if (result.is_object()) {
			const json* meta = nullptr;
			if (result.contains("_meta") && result["_meta"].is_object()) {
				meta = &result["_meta"];
			} else if (result.contains("meta") && result["meta"].is_object()) {
				meta = &result["meta"];
			}
			if (meta) {
				metaError = meta->value("error", "");
			}
		}
		if (!metaError.empty()) {
			emit(AcpTranscriptLine::Kind::Error, metaError);
		} else if (stop == "refusal") {
			emit(AcpTranscriptLine::Kind::Error,
				 "Provider refused the turn (auth, model, or policy). "
				 "Check agent credentials and model, then restart the session.");
		}
		emit(AcpTranscriptLine::Kind::System, "Turn ended (" + stop + ")");
		return;
	}

	(void)method;
}

bool AcpClient::prompt(const std::string& text) {
	if (!connected() || m_promptInFlight || text.empty()) {
		return false;
	}
	emit(AcpTranscriptLine::Kind::User, text);
	json promptArr = json::array();
	promptArr.push_back({{"type", "text"}, {"text", text}});
	json params = {{"sessionId", m_sessionId}, {"prompt", promptArr}};
	if (!sendRequest("session/prompt", std::move(params), &m_promptId)) {
		return false;
	}
	m_promptInFlight = true;
	return true;
}

void AcpClient::cancel() {
	if (m_sessionId.empty()) {
		return;
	}
	sendNotification("session/cancel", {{"sessionId", m_sessionId}});
	while (!m_permissions.empty()) {
		answerPermission(m_permissions.front().id, {}, true);
	}
	if (m_promptInFlight) {
		m_promptInFlight = false;
		m_promptId = -1;
		emit(AcpTranscriptLine::Kind::System, "Turn cancelled");
	}
}

bool AcpClient::pathAllowed(const std::string& absPath) const {
	if (m_launch.cwd.empty()) {
		return false;
	}
	const std::string root = CodeBridge::normalizePath(m_launch.cwd);
	const std::string path = CodeBridge::normalizePath(absPath);
	if (path == root) {
		return true;
	}
#if defined(_WIN32)
	const char sep = '\\';
#else
	const char sep = '/';
#endif
	if (path.size() <= root.size()) {
		return false;
	}
	if (path.compare(0, root.size(), root) != 0) {
		return false;
	}
	return path[root.size()] == sep;
}

bool AcpClient::setConfigOption(const std::string& configId, const std::string& value) {
	if (!connected() || configId.empty()) {
		return false;
	}
	for (auto& opt : m_configOptions) {
		if (opt.id == configId) {
			opt.currentValue = value;
			break;
		}
	}
	json params = {{"sessionId", m_sessionId}, {"configId", configId}, {"value", value}};
	return sendRequest("session/set_config_option", std::move(params));
}

void AcpClient::applyConfigOptions(const json& arr) {
	m_configOptions.clear();
	if (!arr.is_array()) {
		return;
	}

	const auto parseChoices = [](const json& options, std::vector<AcpConfigChoice>& out) {
		if (!options.is_array()) {
			return;
		}
		for (const auto& o : options) {
			if (!o.is_object()) {
				continue;
			}
			if (o.contains("group") && o.contains("options") && o["options"].is_array()) {
				for (const auto& inner : o["options"]) {
					if (!inner.is_object()) {
						continue;
					}
					AcpConfigChoice c;
					c.value = inner.value("value", "");
					c.name = inner.value("name", c.value);
					if (!c.value.empty()) {
						out.push_back(std::move(c));
					}
				}
				continue;
			}
			AcpConfigChoice c;
			c.value = o.value("value", "");
			c.name = o.value("name", c.value);
			if (!c.value.empty()) {
				out.push_back(std::move(c));
			}
		}
	};

	for (const auto& o : arr) {
		if (!o.is_object()) {
			continue;
		}
		AcpConfigOption opt;
		opt.id = o.value("id", "");
		opt.name = o.value("name", opt.id);
		opt.currentValue = o.value("currentValue", "");
		if (o.contains("options")) {
			parseChoices(o["options"], opt.choices);
		}
		if (!opt.id.empty()) {
			m_configOptions.push_back(std::move(opt));
		}
	}
}

void AcpClient::answerPermission(int id, const std::string& optionId, bool cancelled) {
	for (auto it = m_permissions.begin(); it != m_permissions.end(); ++it) {
		if (it->id == id) {
			m_permissions.erase(it);
			break;
		}
	}
	json outcome;
	if (cancelled) {
		outcome = {{"outcome", "cancelled"}};
	} else {
		outcome = {{"outcome", "selected"}, {"optionId", optionId}};
	}
	sendResponse(id, {{"outcome", outcome}});
}

} // namespace rigkit

