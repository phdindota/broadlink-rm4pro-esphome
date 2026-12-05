#!/bin/bash
set -e

echo "=== Broadlink RM4 Pro ESPHome Installer ==="

# Find PlatformIO LibreTiny path
LT_PATH=$(find ~/.platformio/platforms -maxdepth 1 -name "libretiny" -type d 2>/dev/null | head -1)
if [ -z "$LT_PATH" ]; then
    echo "LibreTiny not found. Install ESPHome and compile once first."
    exit 1
fi

echo "Found LibreTiny at: $LT_PATH"

# Install board definition
echo "Installing board definition..."
cp board/broadlink-rm4pro.json "$LT_PATH/boards/"
cp board/broadlink-rm4pro.h "$LT_PATH/boards/variants/"
cp board/broadlink-rm4pro.c "$LT_PATH/boards/variants/"

# Also install to ltchiptool
LT_CHIP=$(python3 -c "import ltchiptool; import os; print(os.path.join(os.path.dirname(ltchiptool.__file__), 'boards'))" 2>/dev/null || true)
if [ -n "$LT_CHIP" ] && [ -d "$LT_CHIP" ]; then
    echo "Installing to ltchiptool boards..."
    cp board/broadlink-rm4pro.json "$LT_CHIP/"
fi

# Apply digitalRead patch
echo "Patching wiring_digital.c for IRQ digitalRead fix..."
WIRING="$LT_PATH/cores/realtek-amb/arduino/src/wiring_digital.c"
if grep -q "gpio_irq_read" "$WIRING" 2>/dev/null; then
    echo "Patch already applied."
else
    cp "$WIRING" "${WIRING}.bak"
    sed -i 's/pinCheckGetData(pinNumber, PIN_GPIO, LOW);/pinCheckGetData(pinNumber, PIN_GPIO | PIN_IRQ, LOW);\n\tif (pinEnabled(pin, PIN_IRQ) \&\& data->irq) {\n\t\treturn (PinStatus)gpio_irq_read(data->irq);\n\t}/' "$WIRING"
    echo "Patch applied successfully."
fi

echo ""
echo "=== Installation complete ==="
echo "Pin Map:"
echo "  IR TX:     PA04 (pin 4)  - via PWM carrier in ir_tx.h"
echo "  IR RX:     PA18 (pin 18) - remote_receiver component"
echo "  Button:    PA19 (pin 19) - physical reset button"
echo "  LED:       PA07 (pin 7)  - status LED"
echo "  RF:        PA20 data + UART0 PA14/PA13 to the RF module - rm4_rf component (see docs/RF_PROTOCOL.md)"
echo ""
echo "Copy rm4pro.yaml and ir_tx.h to your ESPHome config directory."
echo "Update secrets.yaml with your WiFi credentials."
echo "First flash requires UART - see README.md for instructions."
