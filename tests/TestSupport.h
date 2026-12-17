#pragma once

#include <cstdio>

#define TEST_REQUIRE_FALSE(...) \
	do { \
		if ((__VA_ARGS__)) { \
			std::fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #__VA_ARGS__); \
			return false; \
		} \
	} while (false)

namespace SettingsTests
{
	bool PoseAndCameraOffset();
	bool ProfileRules();
	bool SettingsIO();
	bool RuntimeHelpers();
	bool ProfilePersistence();
	bool RotationMath();
}
