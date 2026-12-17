#include "TestSupport.h"

#include <array>
#include <cstdio>

int main()
{
	struct TestCase
	{
		const char* name;
		bool (*run)();
	};
	const std::array tests{
		TestCase{ "aim pose and camera offset", SettingsTests::PoseAndCameraOffset },
		TestCase{ "profile matching and zoom memory", SettingsTests::ProfileRules },
		TestCase{ "settings validation and JSON", SettingsTests::SettingsIO },
		TestCase{ "runtime helper behavior", SettingsTests::RuntimeHelpers },
		TestCase{ "profile persistence and debug logging", SettingsTests::ProfilePersistence },
		TestCase{ "rotation frame math", SettingsTests::RotationMath }
	};
	for (const auto& test : tests) {
		if (!test.run()) {
			std::fprintf(stderr, "FAILED: %s\n", test.name);
			return 1;
		}
		std::fprintf(stdout, "PASSED: %s\n", test.name);
	}
	return 0;
}
