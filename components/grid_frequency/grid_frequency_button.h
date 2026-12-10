// Grid frequency measurement – button to reset the grid time deviation
// Copyright (C) 2026 BaronT808 – GPL-3.0
#pragma once

#include "esphome/core/defines.h"
#ifdef USE_BUTTON
#include "esphome/components/button/button.h"
#include "esphome/core/helpers.h"
#include "grid_frequency.h"

namespace esphome {
namespace grid_frequency {

class GridTimeResetButton : public button::Button, public Parented<GridFrequencyComponent> {
 protected:
  void press_action() override { this->parent_->reset_grid_time(); }
};

}  // namespace grid_frequency
}  // namespace esphome
#endif
