#include "../src/Settings.h"

#include <limits>
#include <sstream>

int main()
{
	FineZoom3::Settings settings;
	float minimum = 0.0F;
	float maximum = 0.0F;
	if (!FineZoom3::CalculateZoomBounds(1.5F, settings, minimum, maximum) ||
		minimum != 1.5F || maximum != 6.0F) {
		return 1;
	}
	settings.minZoomRatio = 0.5F;
	settings.maxZoomRatio = 2.0F;
	if (!FineZoom3::CalculateZoomBounds(2.0F, settings, minimum, maximum) ||
		minimum != 1.0F || maximum != 4.0F) {
		return 2;
	}
	settings.minZoomRatio = 3.0F;
	if (FineZoom3::ValidSettings(settings)) {
		return 3;
	}
	settings.minZoomRatio = 0.5F;
	settings.zoomStep = 0.0F;
	if (FineZoom3::ValidSettings(settings)) {
		return 4;
	}
	settings.zoomStep = 0.5F;
	settings.pitch = std::numeric_limits<float>::quiet_NaN();
	if (FineZoom3::ValidSettings(settings)) {
		return 5;
	}
	settings.pitch = 181.0F;
	if (FineZoom3::ValidSettings(settings)) {
		return 6;
	}
	settings.pitch = 0.0F;
	settings.offsetZ = std::numeric_limits<float>::infinity();
	if (FineZoom3::ValidSettings(settings)) {
		return 7;
	}
	settings.offsetZ = 0.0F;
	if (FineZoom3::CalculateZoomBounds(0.0F, settings, minimum, maximum) ||
		FineZoom3::CalculateZoomBounds(std::numeric_limits<float>::max(), settings, minimum, maximum)) {
		return 8;
	}
	settings.zoomStep = 0.125F;
	settings.offsetX = -2.25F;
	settings.offsetY = 3.5F;
	settings.offsetZ = 4.75F;
	settings.yaw = 17.0F;
	settings.pitch = -25.0F;
	settings.roll = 42.0F;
	std::stringstream saved;
	FineZoom3::WriteSettings(saved, settings);
	FineZoom3::Settings loaded;
	if (!FineZoom3::ReadSettings(saved, loaded) ||
		loaded.zoomStep != settings.zoomStep || loaded.minZoomRatio != settings.minZoomRatio ||
		loaded.maxZoomRatio != settings.maxZoomRatio || loaded.offsetX != settings.offsetX ||
		loaded.offsetY != settings.offsetY || loaded.offsetZ != settings.offsetZ ||
		loaded.yaw != settings.yaw || loaded.pitch != settings.pitch || loaded.roll != settings.roll) {
		return 9;
	}
	std::istringstream malformed("{\"zoomStep\":0.5}");
	if (FineZoom3::ReadSettings(malformed, loaded) || loaded.yaw != settings.yaw) {
		return 10;
	}
	std::stringstream extraSource;
	FineZoom3::WriteSettings(extraSource, settings);
	std::istringstream extra(extraSource.str() + "extra");
	if (FineZoom3::ReadSettings(extra, loaded)) {
		return 11;
	}
	return 0;
}
