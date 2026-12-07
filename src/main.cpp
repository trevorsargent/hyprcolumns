#include "ColumnsAlgorithm.hpp"

#include <hyprland/src/plugins/PluginAPI.hpp>

static HANDLE PHANDLE = nullptr;

APICALL EXPORT std::string PLUGIN_API_VERSION() {
    return HYPRLAND_API_VERSION;
}

APICALL EXPORT PLUGIN_DESCRIPTION_INFO PLUGIN_INIT(HANDLE handle) {
    PHANDLE = handle;

    const std::string HASH        = __hyprland_api_get_hash();
    const std::string CLIENT_HASH = __hyprland_api_get_client_hash();
    if (HASH != CLIENT_HASH) {
        HyprlandAPI::addNotification(PHANDLE, "[hyprcolumns] built against different Hyprland headers; rebuild it", CHyprColor{1.0, 0.2, 0.2, 1.0}, 8000);
        throw std::runtime_error("[hyprcolumns] version mismatch");
    }

    if (!HyprlandAPI::addTiledAlgo(PHANDLE, "columns", &typeid(CColumnsAlgorithm), [] { return makeUnique<CColumnsAlgorithm>(); }))
        throw std::runtime_error("[hyprcolumns] could not register the columns layout");

    return {"hyprcolumns", "Column layout: new windows join the focused column", "trevorsargent", HYPRCOLUMNS_VERSION};
}

APICALL EXPORT void PLUGIN_EXIT() {}
