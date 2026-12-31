#pragma once

#include <cstdint>

namespace TrackerHttpServer {

void Start(uint16_t port = 8080);
void Stop();
void Update();

} // namespace TrackerHttpServer
