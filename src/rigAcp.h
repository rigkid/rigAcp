#pragma once

#include "core/pack/IPack.h"

namespace rigkit {

/**
 * @brief Optional Agent Client Protocol client (stdio JSON-RPC + CCode bridge).
 * @details No UI — hosts spawn agents via @ref AcpClient. Opt-in author
 * tool; keep off lean Pi install apps.
 */
class rigAcp : public IPack {
  public:
	rigAcp();

	bool init() override;
	void setup() override;
};

} // namespace rigkit
