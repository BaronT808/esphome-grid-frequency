"""Button to reset the grid time deviation of grid_frequency.

Copyright (C) 2026 BaronT808 – GPL-3.0
"""

import esphome.codegen as cg
from esphome.components import button
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_CONFIG

from .sensor import GridFrequencyComponent, grid_frequency_ns

DEPENDENCIES = ["sensor"]

CONF_GRID_FREQUENCY_ID = "grid_frequency_id"

GridTimeResetButton = grid_frequency_ns.class_(
    "GridTimeResetButton", button.Button, cg.Parented.template(GridFrequencyComponent)
)

CONFIG_SCHEMA = button.button_schema(
    GridTimeResetButton,
    entity_category=ENTITY_CATEGORY_CONFIG,
    icon="mdi:clock-start",
).extend(
    {
        cv.GenerateID(CONF_GRID_FREQUENCY_ID): cv.use_id(GridFrequencyComponent),
    }
)


async def to_code(config):
    var = await button.new_button(config)
    await cg.register_parented(var, config[CONF_GRID_FREQUENCY_ID])
