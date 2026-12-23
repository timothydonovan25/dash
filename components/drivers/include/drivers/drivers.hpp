// The concrete drivers. One class per chip, each implementing one hal
// interface and knowing nothing about the application.
//
// Written against datasheets and a netlist, which is not the same as
// working: docs/bringup.md's status table says what has run on the board.
// What only a bench can settle is marked BRINGUP. To check one, work down
// DIAG → Sensors.
#pragma once
#include "drivers/clock.hpp"
#include "drivers/pod.hpp"
#include "drivers/ili9488.hpp"
#include "drivers/icm42688p.hpp"
#include "drivers/pa1616d.hpp"
#include "drivers/engine_sense.hpp"
#include "drivers/nvs_storage.hpp"
#include "drivers/sdcard.hpp"
#include "drivers/pca9955b.hpp"
#include "drivers/vin_sense.hpp"
