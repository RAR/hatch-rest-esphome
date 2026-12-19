#pragma once
#include <cstdio>
#define ESP_LOGCONFIG(tag, ...) do { (void)(tag); if (false) std::printf(__VA_ARGS__); } while (0)
#define ESP_LOGI(tag, ...) do { (void)(tag); if (false) std::printf(__VA_ARGS__); } while (0)
#define ESP_LOGW(tag, ...) do { (void)(tag); if (false) std::printf(__VA_ARGS__); } while (0)
