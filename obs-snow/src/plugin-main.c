#include <obs-module.h>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-snow", "en-US")

extern struct obs_source_info snow_source_info;

bool obs_module_load(void)
{
	obs_register_source(&snow_source_info);
	blog(LOG_INFO, "[obs-snow] plugin loaded (v1.0.0)");
	return true;
}

void obs_module_unload(void)
{
	blog(LOG_INFO, "[obs-snow] plugin unloaded");
}
