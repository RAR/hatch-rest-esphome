"""A web page served by the Hatch itself: light, sound, touch ring, schedules and settings, with nothing else needed
in the house. See web_api.h for what the page asks and hatch_web.h for how it is answered on the device."""
from esphome.components import socket
import esphome.codegen as cg
from esphome.components import binary_sensor, light, media_player, number, sensor, switch, text_sensor, web_server_base, wifi
from esphome.components.web_server_base import CONF_WEB_SERVER_BASE_ID
import esphome.config_validation as cv
import esphome.final_validate as fv
from esphome.const import CONF_ID
from voluptuous import Match

CODEOWNERS = []
DEPENDENCIES = ["wifi", "hatch_plus"]
AUTO_LOAD = ["web_server_base", "json"]

hatch_web_ns = cg.esphome_ns.namespace("hatch_web")
HatchWeb = hatch_web_ns.class_("HatchWeb", cg.Component)
HatchPlus = cg.esphome_ns.namespace("hatch_plus").class_("HatchPlus", cg.Component)
HatchDisplay = cg.esphome_ns.namespace("hatch_display").class_("HatchDisplay", cg.Component)
SdCacheMediaSource = cg.esphome_ns.namespace("sd_cache").class_("SdCacheMediaSource", cg.Component)

CONF_SHOW_ADDRESS_AT_START = "show_address_at_start"
CONF_PASSWORD = "password"
CONF_FIRST_LOGIN_PASSWORD = "first_login_password"
CONF_SETUP_AP = "setup_ap"
CONF_OPTIONAL_PASSWORD = "optional_password"
CONF_SETUP_AP_PASSWORD = "setup_ap_password"
CONF_TRAVEL_MODE = "travel_mode"
HatchPlusPower = cg.esphome_ns.namespace("hatch_plus_power").class_("HatchPlusPower", cg.Component)
REQUIRED = {
    "controller_id": HatchPlus, "light_id": light.LightState, "media_player_id": media_player.MediaPlayer,
    "clock_light_id": light.LightState, "display_id": HatchDisplay,
    "loop_switch_id": switch.Switch, "clock_switch_id": switch.Switch, "clock_follow_switch_id": switch.Switch,
    "lock_switch_id": switch.Switch, "rainbow_switch_id": switch.Switch,
}
OPTIONAL = {
            # The card's sound source (the 2nd generation): its sound files, recordings, the Hatch app's favourites, the
            # place in a track. A Hatch without a card (the 1st generation) names its own sounds instead (`sounds`).
            "source_id": SdCacheMediaSource,
            "battery_id": sensor.Sensor, "external_power_id": binary_sensor.BinarySensor, "wireless_power_id": binary_sensor.BinarySensor,
            "charging_id": binary_sensor.BinarySensor,
            # For the page where there is no Home Assistant: the loudest volume, and what the unit reports about itself.
            "volume_limit_id": number.Number, "pulse_strength_id": number.Number, "amplifier_problem_id": binary_sensor.BinarySensor,
            "restart_reason_id": text_sensor.TextSensor, "start_count_id": sensor.Sensor,
            # Where the timezone in use, and who said it, is told to Home Assistant.
            "time_zone_id": text_sensor.TextSensor}

# The page's groups of sounds, in its order (catalog.json's "kinds").
SOUND_KINDS = ["basics", "sleep", "stories", "music", "meditation", "wake_ups"]
OWN_SOUND = cv.Schema({
    cv.Required("name"): cv.All(cv.string_strict, cv.Length(min=1, max=40)),
    cv.Required("uri"): cv.All(cv.string_strict, Match(r"[a-z][a-z-]*://\S+\Z")),
    cv.Optional("kind", default="basics"): cv.one_of(*SOUND_KINDS, lower=True),
})

CONFIG_SCHEMA = cv.Schema({
    cv.GenerateID(): cv.declare_id(HatchWeb),
    cv.GenerateID(CONF_WEB_SERVER_BASE_ID): cv.use_id(web_server_base.WebServerBase),
    **{cv.Required(key): cv.use_id(kind) for key, kind in REQUIRED.items()},
    **{cv.Optional(key): cv.use_id(kind) for key, kind in OPTIONAL.items()},
    # A Hatch that no Home Assistant has connected to scrolls its address across the clock once it has joined the
    # Wi-Fi (and again if the address changes): that is how someone without Home Assistant finds this page.
    cv.Optional(CONF_SHOW_ADDRESS_AT_START, default=True): cv.boolean,
    # The sounds the Hatch has of its own, offered on the page in this order: for a Hatch without a card, whose page
    # then has no sound files, recordings or Hatch app favourites to read. A name the Hatch's "Stock Sound" select
    # has too is how a favourite that names its stock sound is shown and played again.
    cv.Optional("sounds", default=[]): cv.ensure_list(OWN_SOUND),
    cv.Optional(CONF_PASSWORD): cv.All(cv.string_strict, Match(r"[A-Za-z0-9._~-]{16,63}\Z")),
    cv.Optional(CONF_FIRST_LOGIN_PASSWORD): cv.All(cv.string_strict, Match(r"[A-Za-z0-9._~-]{8,63}\Z")),
    # The page asks for no sign-in until its people choose a password on it (Settings); they can take it off again.
    cv.Optional(CONF_OPTIONAL_PASSWORD, default=False): cv.boolean,
    # For a Hatch that goes to another house: starting over also forgets what the original firmware kept in the
    # flash's settings store (its Wi-Fi, its settings). Its namespace NVSC stays, and nothing of the original's is
    # touched at an ordinary start.
    cv.Optional("forget_stock_data", default=False): cv.boolean,
    # A new Hatch gets a few touch ring items of its own (sounds every card has), so a tap on its top does something
    # before anyone has opened the page. Only once, and only onto an empty ring.
    cv.Optional("starter_ring", default=False): cv.boolean,
    # Speak the set-up along (needs the sound source built with voice_prompts: true).
    cv.Optional("voice_prompts", default=False): cv.boolean,
    cv.Optional(CONF_SETUP_AP, default=False): cv.boolean,
    # "generated": each unit makes its own set-up Wi-Fi password at its first start (8 digits, kept on the unit) and
    # scrolls it on its clock when the set-up is opened with the button: an image built once can go to anyone. The
    # fallback AP's password in the config is then only used should that fail.
    cv.Optional(CONF_SETUP_AP_PASSWORD, default="fixed"): cv.one_of("fixed", "generated", lower=True),
    # An ESPHome OTA whose password each unit makes for itself at its first start (16 letters and digits, kept on the
    # unit, shown on its page after sign-in): with a key Home Assistant gives at runtime, uploads without that key
    # need it, and nobody else knows it.
    # The Hatch's update entity (update: platform: hatch_update): the page then shows the firmware's version, looks
    # for a newer one and installs it on a tap, for a Hatch without Home Assistant.
    cv.Optional("update_id"): cv.use_id(cg.esphome_ns.namespace("update").class_("UpdateEntity")),
    # A switch that says the Hatch may install a newer firmware by itself (the config does the installing).
    cv.Optional("auto_update_id"): cv.use_id(cg.esphome_ns.namespace("switch_").class_("Switch")),
    # The switch that takes new versions before everyone else (the early channel): the page sets it too.
    cv.Optional("early_update_id"): cv.use_id(cg.esphome_ns.namespace("switch_").class_("Switch")),
    # A text entity holding an update address set by hand (the config applies it).
    cv.Optional("update_address_id"): cv.use_id(cg.esphome_ns.namespace("text").class_("Text")),
    # The text the clock scrolls while "Show the clock" is off (Home Assistant's "Display Text"): the page sets it too.
    cv.Optional("display_text_id"): cv.use_id(cg.esphome_ns.namespace("text").class_("Text")),
    cv.Optional("generated_ota_password"): cv.use_id(cg.esphome_ns.namespace("esphome").class_("ESPHomeOTAComponent")),
    # Travel mode (travel.h; a Rest+ only, found at the start): the Wi-Fi off and the set-up network closed until
    # the bottom button is held three seconds again. Needs the power component (which board this is, the power
    # button, external power) and the bottom button.
    cv.Optional(CONF_TRAVEL_MODE): cv.Schema({
        cv.Required("hatch_plus_power_id"): cv.use_id(HatchPlusPower),
        cv.Required("button_id"): cv.use_id(binary_sensor.BinarySensor),
        cv.GenerateID("wifi_id"): cv.use_id(wifi.WiFiComponent),
    }),
}).extend(cv.COMPONENT_SCHEMA)


def _validate_setup(config):
    if "source_id" not in config and (config["starter_ring"] or config["voice_prompts"]):
        raise cv.Invalid("starter_ring and voice_prompts play the card's sounds: they need source_id")
    # ESPHome sizes the network's table of connections from what its components say they need. Nothing spoke for the
    # browsers on this page or for the update's own request: with Home Assistant, Music Assistant and a browser all
    # coming back after a start the table was full, and the page turned connections away for a minute or two
    # (measured 2026-12-10: "httpd_accept_conn: error in accept (23)" with every one of 14 in use).
    socket.consume_sockets(5, "hatch_web")(config)
    initial = CONF_FIRST_LOGIN_PASSWORD in config
    if initial and (not config[CONF_SETUP_AP] or CONF_PASSWORD in config):
        raise cv.Invalid("first_login_password requires setup_ap and replaces password")
    if CONF_TRAVEL_MODE in config:
        networks = fv.full_config.get().get("wifi", {})
        # It hands the kept network back to ESPHome's Wi-Fi by having it read again what the set-up screen saved.
        if not config[CONF_SETUP_AP] or networks.get("networks") or "ap" not in networks:
            raise cv.Invalid("travel_mode is for a build whose Wi-Fi is given on the Hatch's set-up screen (setup_ap, wifi with ap and no network of its own)")
    if config[CONF_SETUP_AP]:
        full = fv.full_config.get()
        fallback = full.get("wifi", {}).get("ap", {})
        # An open set-up Wi-Fi is allowed where the page makes its people choose a password on its first screen
        # (first_login_password); a page with a password built in keeps needing a protected one.
        free = initial or config[CONF_OPTIONAL_PASSWORD]
        if not (free or CONF_PASSWORD in config) or (not free and not fallback.get("password")):
            raise cv.Invalid("Hatch Wi-Fi setup needs a browser password, and a protected fallback AP unless the page's first screen sets the password")
        if "captive_portal" in full or "web_server" in full:
            raise cv.Invalid("Hatch Wi-Fi setup owns the browser interface. Remove captive_portal and web_server.")


FINAL_VALIDATE_SCHEMA = _validate_setup


async def to_code(config):
    base = await cg.get_variable(config[CONF_WEB_SERVER_BASE_ID])
    var = cg.new_Pvariable(config[CONF_ID], base)
    await cg.register_component(var, config)
    for key in list(REQUIRED) + [k for k in OPTIONAL if k in config]:
        cg.add(getattr(var, "set_" + key[:-3])(await cg.get_variable(config[key])))
    cg.add(var.set_show_address_at_start(config[CONF_SHOW_ADDRESS_AT_START]))
    if "source_id" in config:
        cg.add_define("USE_HATCH_WEB_CARD")
    for sound in config["sounds"]:
        cg.add(var.add_own_sound(sound["name"], sound["uri"], SOUND_KINDS.index(sound["kind"])))
    if CONF_PASSWORD in config:
        cg.add(var.set_password(config[CONF_PASSWORD]))
    if CONF_FIRST_LOGIN_PASSWORD in config:
        cg.add(var.set_first_login_password(config[CONF_FIRST_LOGIN_PASSWORD]))
    if config[CONF_OPTIONAL_PASSWORD]:
        if CONF_PASSWORD in config or CONF_FIRST_LOGIN_PASSWORD in config:
            raise cv.Invalid("optional_password stands instead of password and first_login_password")
        cg.add(var.set_optional_password(True))
    if config["voice_prompts"]:
        cg.add(var.set_voice(True))
    if config["starter_ring"]:
        cg.add(var.set_starter_ring(True))
    if config["forget_stock_data"]:
        cg.add(var.set_forget_stock_data(True))
    if CONF_PASSWORD in config or CONF_FIRST_LOGIN_PASSWORD in config or config[CONF_OPTIONAL_PASSWORD]:
        cg.add_define("USE_WEBSERVER_AUTH")
        cg.add_define("USE_WEBSERVER_AUTH_DIGEST")
    if config[CONF_SETUP_AP]:
        cg.add_define("USE_HATCH_WEB_SETUP")
        if config[CONF_SETUP_AP_PASSWORD] == "generated":
            cg.add(var.set_generate_ap_password(True))
    if "update_id" in config:
        cg.add_define("USE_HATCH_WEB_UPDATE")
        cg.add(var.set_update(await cg.get_variable(config["update_id"])))
        cg.add(var.set_update_component(await cg.get_variable(config["update_id"])))
        if "auto_update_id" in config:
            cg.add(var.set_auto_update(await cg.get_variable(config["auto_update_id"])))
        if "early_update_id" in config:
            cg.add(var.set_early_update(await cg.get_variable(config["early_update_id"])))
        if "update_address_id" in config:
            cg.add(var.set_update_address(await cg.get_variable(config["update_address_id"])))
    if "display_text_id" in config:
        cg.add(var.set_display_text(await cg.get_variable(config["display_text_id"])))
    if CONF_TRAVEL_MODE in config:
        travel = config[CONF_TRAVEL_MODE]
        cg.add_define("USE_HATCH_WEB_TRAVEL")
        cg.add(var.set_travel_power(await cg.get_variable(travel["hatch_plus_power_id"])))
        cg.add(var.set_travel_button(await cg.get_variable(travel["button_id"])))
        # In the generated set-up code, so before any component (the Wi-Fi among them) is set up.
        cg.add(var.travel_early(await cg.get_variable(travel["wifi_id"])))
    if "generated_ota_password" in config:
        cg.add_define("USE_HATCH_WEB_OTA_PASSWORD")
        cg.add(var.set_ota(await cg.get_variable(config["generated_ota_password"])))
    cg.add_define("USE_HATCH_WEB")
    # Home Assistant reports its timezone with the time, and ESPHome's API connection puts it into the clock when
    # this is defined. ESPHome's Home Assistant time defines it only where the configuration names no timezone; the
    # configurations here name one (the timezone a Hatch runs on before anyone has said another, the same wherever
    # the image is built), so it is defined here. What then becomes of a report is this component's to say
    # (zone_book.h): it is kept, and used unless the Hatch's people chose a timezone on the page.
    cg.add_define("USE_HOMEASSISTANT_TIMEZONE")
    # The Wi-Fi set-up page (captive_portal) brings ESPHome's "upload a firmware file" address (/update) with it, with
    # no password. Until now the web server only ran while that set-up page was up. This component keeps the server
    # running, so the upload is held to exactly that: with this define it only answers while the set-up page is
    # active (see OTARequestHandler::canHandle in esphome/components/web_server/ota). Updates otherwise go through
    # ESPHome's own protected way, as before.
    cg.add_define("USE_WEBSERVER_OTA_DISABLED")
