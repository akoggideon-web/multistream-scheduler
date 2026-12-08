/*
Multistream Scheduler for OBS — schedule streams and go live on several platforms at once.
Copyright (C) 2026 Stories by Akog

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#include "destinations.hpp"
#include "dock.hpp"
#include "scheduler.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <plugin-support.h>

#include <QMainWindow>
#include <QMetaObject>
#include <QPointer>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")

namespace {

QPointer<ms::SchedulerDock> g_dock;

struct HotkeyDef {
	const char *name;
	const char *textKey;
	const char *slot;
	obs_hotkey_id id = OBS_INVALID_HOTKEY_ID;
};

HotkeyDef g_hotkeys[] = {
	{"multistream_scheduler.start_all", "Hotkey.StartAll", "startAllDestinations"},
	{"multistream_scheduler.stop_all", "Hotkey.StopAll", "stopAllDestinations"},
};

void hotkeyPressed(void *data, obs_hotkey_id, obs_hotkey_t *, bool pressed)
{
	if (!pressed || !g_dock)
		return;
	auto *def = static_cast<HotkeyDef *>(data);
	// Hotkeys fire on OBS's hotkey thread; hop to the UI thread.
	QMetaObject::invokeMethod(g_dock, def->slot, Qt::QueuedConnection);
}

void saveCallback(obs_data_t *saveData, bool saving, void *)
{
	if (saving) {
		obs_data_t *obj = obs_data_create();
		for (auto &h : g_hotkeys) {
			obs_data_array_t *arr = obs_hotkey_save(h.id);
			obs_data_set_array(obj, h.name, arr);
			obs_data_array_release(arr);
		}
		obs_data_set_obj(saveData, "multistream-scheduler", obj);
		obs_data_release(obj);
	} else {
		obs_data_t *obj = obs_data_get_obj(saveData, "multistream-scheduler");
		if (!obj)
			return;
		for (auto &h : g_hotkeys) {
			obs_data_array_t *arr = obs_data_get_array(obj, h.name);
			obs_hotkey_load(h.id, arr);
			obs_data_array_release(arr);
		}
		obs_data_release(obj);
	}
}

void frontendEvent(enum obs_frontend_event event, void *)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		ms::Multistream::instance().onMainStreamStarted();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STOPPING:
		ms::Multistream::instance().onMainStreamStopping();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		ms::Multistream::instance().onMainStreamStopping(); // in case it stopped without "stopping"
		ms::Scheduler::instance().onMainStreamStopped();
		break;
	case OBS_FRONTEND_EVENT_EXIT:
	case OBS_FRONTEND_EVENT_SCRIPTING_SHUTDOWN:
		ms::Scheduler::instance().shutdown();
		ms::Multistream::instance().save();
		ms::Multistream::instance().shutdown();
		break;
	default:
		break;
	}
	if (g_dock && (event == OBS_FRONTEND_EVENT_STREAMING_STARTED || event == OBS_FRONTEND_EVENT_STREAMING_STOPPED))
		g_dock->refreshHeader();
}

} // namespace

bool obs_module_load(void)
{
	char *config = obs_module_config_path("");
	QString configDir = QString::fromUtf8(config ? config : "");
	bfree(config);

	ms::Multistream::instance().load(configDir);
	ms::Scheduler::instance().load(configDir);

	auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	auto *dock = new ms::SchedulerDock(main);
	g_dock = dock;
	if (!obs_frontend_add_dock_by_id("multistream_scheduler_dock", obs_module_text("DockTitle"), dock)) {
		obs_log(LOG_WARNING, "could not add the control dock");
		delete dock;
	}

	for (auto &h : g_hotkeys)
		h.id = obs_hotkey_register_frontend(h.name, obs_module_text(h.textKey), hotkeyPressed, &h);
	obs_frontend_add_save_callback(saveCallback, nullptr);
	obs_frontend_add_event_callback(frontendEvent, nullptr);

	obs_log(LOG_INFO, "plugin loaded (version %s)", PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
	obs_frontend_remove_save_callback(saveCallback, nullptr);
	obs_frontend_remove_event_callback(frontendEvent, nullptr);
	for (auto &h : g_hotkeys)
		obs_hotkey_unregister(h.id);
	obs_log(LOG_INFO, "plugin unloaded");
}

MODULE_EXPORT const char *obs_module_description(void)
{
	return "Schedule streams and go live on several platforms at once.";
}
