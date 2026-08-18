#pragma once

#include "core/IApp.h"
#include "core/util/CommandLineArgs.h"

class AcpDemoApp : public rigkit::IApp {
  public:
	AcpDemoApp() {
		window().width = 800;
		window().height = 480;
		window().title = "rigAcp — acpDemo";
	}

	void parseCommandLineArgs(const rigkit::CommandLineArgs& args) override;
	void setup() override;
	void update(float) override {}
	void draw() override {}

	bool smokeFailed() const { return m_smoke && !m_smokeOk; }

  private:
	bool runSmoke();

	bool m_smoke = false;
	bool m_smokeOk = false;
};
