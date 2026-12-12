// Grid frequency measurement – ADC on the RP2040 / RP2350 (experimental)
// Copyright (C) 2026 BaronT808 – GPL-3.0
//
// The ADC runs free at a fixed rate (48 MHz ADC clock from the crystal,
// divided down). Two DMA channels take turns writing the samples into a ring
// buffer: when one has filled the ring once, it starts the other, so the
// stream has no gaps. read() copies what arrived since the last call.
#include "adc_source.h"
#ifdef USE_RP2040

#include "esphome/core/log.h"

#include <hardware/adc.h>
#include <hardware/dma.h>

namespace esphome {
namespace grid_frequency {

static const char *const TAG = "grid_frequency";

// 8192 samples = 0.4 s at 20 kHz. The DMA ring needs the buffer aligned to
// its size.
static constexpr uint32_t RING_BITS = 14;  // bytes = 1 << RING_BITS
static constexpr uint32_t RING_SAMPLES = (1u << RING_BITS) / sizeof(uint16_t);
static uint16_t s_ring[RING_SAMPLES] __attribute__((aligned(1u << RING_BITS)));

// ADC clock (USB PLL, from the crystal) and cycles per conversion.
static constexpr float ADC_CLOCK_HZ = 48000000.0f;

bool AdcSource::init(int gpio) {
  this->gpio_ = gpio;
  if (gpio < 26 || gpio > 29) {
    ESP_LOGE(TAG, "GPIO%d is not an ADC pin (GPIO26-GPIO28)", gpio);
    return false;
  }
  return true;
}

bool AdcSource::start(uint32_t sample_rate) {
  this->sample_rate_ = sample_rate;
  adc_init();
  adc_gpio_init(this->gpio_);
  adc_select_input(this->gpio_ - 26);
  // FIFO on, DMA request per sample, no error bit, full 12 bit
  adc_fifo_setup(true, true, 1, false, false);
  // one conversion every (1 + div) ADC clock cycles
  adc_set_clkdiv(ADC_CLOCK_HZ / sample_rate - 1.0f);
  adc_fifo_drain();

  this->dma_a_ = dma_claim_unused_channel(false);
  this->dma_b_ = dma_claim_unused_channel(false);
  if (this->dma_a_ < 0 || this->dma_b_ < 0) {
    ESP_LOGE(TAG, "No free DMA channel");
    this->stop();
    return false;
  }
  const int channels[2] = {this->dma_a_, this->dma_b_};
  for (int i = 0; i < 2; i++) {
    dma_channel_config c = dma_channel_get_default_config(channels[i]);
    channel_config_set_transfer_data_size(&c, DMA_SIZE_16);
    channel_config_set_read_increment(&c, false);
    channel_config_set_write_increment(&c, true);
    channel_config_set_ring(&c, true, RING_BITS);
    channel_config_set_dreq(&c, DREQ_ADC);
    channel_config_set_chain_to(&c, channels[1 - i]);
    dma_channel_configure(channels[i], &c, s_ring, &adc_hw->fifo, RING_SAMPLES, false);
  }
  this->read_index_ = 0;
  this->overflow_ = false;
  dma_channel_start(this->dma_a_);
  adc_run(true);
  this->last_read_us_ = now_us();
  this->running_ = true;
  return true;
}

void AdcSource::stop() {
  adc_run(false);
  for (int *ch : {&this->dma_a_, &this->dma_b_}) {
    if (*ch < 0)
      continue;
    // break the chain first, so aborting one does not start the other
    dma_channel_config c = dma_get_channel_config(*ch);
    channel_config_set_chain_to(&c, *ch);
    dma_channel_set_config(*ch, &c, false);
  }
  for (int *ch : {&this->dma_a_, &this->dma_b_}) {
    if (*ch < 0)
      continue;
    dma_channel_abort(*ch);
    dma_channel_unclaim(*ch);
    *ch = -1;
  }
  adc_fifo_drain();
  this->running_ = false;
}

bool AdcSource::take_overflow() {
  bool lost = this->overflow_;
  this->overflow_ = false;
  if (adc_hw->fcs & ADC_FCS_OVER_BITS) {
    // the DMA did not keep up with the ADC FIFO
    hw_set_bits(&adc_hw->fcs, ADC_FCS_OVER_BITS);  // write 1 to clear
    lost = true;
  }
  return lost;
}

bool AdcSource::read(uint16_t *out, uint32_t &count) {
  count = 0;
  if (!this->running_)
    return false;
  const int64_t now = now_us();
  // The ring holds 0.4 s. If the loop was away longer, the DMA has
  // overwritten samples that were not read yet.
  const bool lost = (now - this->last_read_us_) * static_cast<int64_t>(this->sample_rate_) >
                    static_cast<int64_t>(RING_SAMPLES - 256) * 1000000;
  this->last_read_us_ = now;

  uint32_t write_addr;
  if (dma_channel_is_busy(this->dma_a_)) {
    write_addr = dma_hw->ch[this->dma_a_].write_addr;
  } else if (dma_channel_is_busy(this->dma_b_)) {
    write_addr = dma_hw->ch[this->dma_b_].write_addr;
  } else {
    return false;  // just switching channels
  }
  const uint32_t write_index =
      ((write_addr - reinterpret_cast<uintptr_t>(s_ring)) / sizeof(uint16_t)) & (RING_SAMPLES - 1);
  if (lost) {
    // skip what is left, the measurement starts over
    this->overflow_ = true;
    this->read_index_ = write_index;
    return false;
  }
  while (this->read_index_ != write_index && count < MAX_READ) {
    out[count++] = s_ring[this->read_index_];
    this->read_index_ = (this->read_index_ + 1) & (RING_SAMPLES - 1);
  }
  return count > 0;
}

uint32_t AdcSource::full_scale() const { return 4095; }

void AdcSource::dump_config() const {
  ESP_LOGCONFIG(TAG, "  Pin: GPIO%d (ADC input %d) – RP2040/RP2350 support is experimental", this->gpio_,
                this->gpio_ - 26);
}

}  // namespace grid_frequency
}  // namespace esphome

#endif  // USE_RP2040
