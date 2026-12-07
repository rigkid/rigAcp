#include "app.h"

#include "rendering/U_gladGlfw.h"
#include "CodeBridge.h"
#include "core/RigKitEngine.h"
#include "core/pack/MPack.h"
#include "core/util/AppPaths.h"
#include "ecs/MEcs.h"
#include "packs/rigAcp/src/rigAcp.h"
#include "packs/rigComponent/src/rigComponent.h"
#include "packs/rigImGui/src/rigImGui.h"
#include "packs/rigSystems/src/rigSystems.h"

#include <filesystem>
#include <spdlog/spdlog.h>
#include <string>

void AcpDemoApp::parseCommandLineArgs(const rigkit::CommandLineArgs& args) {
	IApp::parseCommandLineArgs(args);
	if (args.hasFlag("smoke")) {
		m_smoke = true;
	}
}

bool AcpDemoApp::runSmoke() {
	auto* ecs = m_engine->getECSManager();
	if (!ecs) {
		return false;
	}
	namespace fs = std::filesystem;
	const fs::path path = fs::path(AppPaths::getDataDir()) / "acp-smoke.txt";
	const std::string abs = path.string();
	const std::string body = "rigAcp CodeBridge ok\n";

	if (!rigkit::CodeBridge::writeText(*ecs, abs, body)) {
		spdlog::error("acpDemo smoke: writeText failed");
		return false;
	}
	auto read = rigkit::CodeBridge::readText(*ecs, abs);
	if (!read || *read != body) {
		spdlog::error("acpDemo smoke: readText mismatch");
		return false;
	}
	spdlog::info("acpDemo smoke: CodeBridge ok ({})", abs);
	return true;
}

void AcpDemoApp::setup() {
	spdlog::info("acpDemo - CodeBridge smoke");
	m_engine->setClearColor(0.10f, 0.11f, 0.14f, 1.0f);

	auto* packs = m_engine->getPackManager();
	if (!packs) {
		return;
	}
	packs->registerPack(std::make_shared<rigkit::rigComponent>());
	packs->registerPack(std::make_shared<rigkit::rigSystems>());
	packs->registerPack(std::make_shared<rigkit::rigImGui>());
	packs->registerPack(std::make_shared<rigkit::rigAcp>());
	packs->initAll();
	packs->setupAll();

	if (m_smoke) {
		m_smokeOk = runSmoke();
		if (!m_smokeOk) {
			spdlog::error("acpDemo --smoke failed");
		} else {
			spdlog::info("acpDemo --smoke ok");
		}
		if (auto* win = m_engine->getWindow()) {
			glfwSetWindowShouldClose(win, GLFW_TRUE);
		}
	}
}
