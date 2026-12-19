import esphome.codegen as cg
from esphome.components import audio, speaker
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_NUM_CHANNELS, CONF_OUTPUT_SPEAKER, CONF_SAMPLE_RATE, PLATFORM_ESP32

AUTO_LOAD = ["audio"]

hatch_differential_ns = cg.esphome_ns.namespace("hatch_differential")
DifferentialSpeaker = hatch_differential_ns.class_("DifferentialSpeaker", cg.Component, speaker.Speaker)


def _set_stream_limits(config):
    # Takes mono or stereo of any sample size the output takes; sends two channels at the same rate and size.
    audio.set_stream_limits(min_bits_per_sample=16, max_bits_per_sample=32, min_channels=1, max_channels=2)(config)
    return config


CONFIG_SCHEMA = cv.All(
    speaker.SPEAKER_SCHEMA.extend(
        {
            cv.GenerateID(): cv.declare_id(DifferentialSpeaker),
            cv.Required(CONF_OUTPUT_SPEAKER): cv.use_id(speaker.Speaker),
            # What a player is told to prefer: the speaker plays one channel, and any rate the output does.
            cv.Optional(CONF_NUM_CHANNELS, default=1): cv.int_range(min=1, max=2),
            cv.Optional(CONF_SAMPLE_RATE, default=48000): cv.int_range(min=8000, max=96000),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    cv.only_on([PLATFORM_ESP32]),
    _set_stream_limits,
)


def _validate_output(config):
    # The output must take two channels at the rate a player is told to prefer.
    audio.final_validate_audio_schema(
        "hatch_differential speaker",
        audio_device=CONF_OUTPUT_SPEAKER,
        channels=2,
        sample_rate=config[CONF_SAMPLE_RATE],
    )(config)
    return config


FINAL_VALIDATE_SCHEMA = _validate_output


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await speaker.register_speaker(var, config)
    cg.add(var.set_output_speaker(await cg.get_variable(config[CONF_OUTPUT_SPEAKER])))
