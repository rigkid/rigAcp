#include "rigAcp.h"

#include <memory>
#include <spdlog/spdlog.h>
#include "core/pack/PackRegistry.h"

namespace rigkit {

rigAcp::rigAcp() : IPack("rigAcp") {}

bool rigAcp::init() {
	spdlog::info("[rigAcp] init");
	return true;
}

void rigAcp::setup() {
	spdlog::info("[rigAcp] setup");
}

} // namespace rigkit

namespace {
struct rigAcpRegistrar {
	rigAcpRegistrar() {
		rigkit::PackRegistry::instance().addFactory("rigAcp", []() {
			return std::shared_ptr<rigkit::IPack>(std::make_shared<rigkit::rigAcp>());
		});
	}
};
static rigAcpRegistrar rigAcp_auto_reg;
} // namespace
