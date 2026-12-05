"""Broadlink RM4 Pro RF front-end (BL3361-1 module, CMT2300A-style radio behind a small MCU).

The RTL8720CF talks to the RF module over UART1 (115200 8E1) to load a radio config and pick
TX/RX mode; the OOK data itself is on PA20 (RTL drives it for TX, the RF module drives it for RX).
See docs/RF_PROTOCOL.md for the reverse-engineered details.
"""

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome import pins
from esphome.components import remote_receiver, uart
from esphome.const import CONF_ID

CODEOWNERS = []
DEPENDENCIES = ["uart"]

CONF_DATA_PIN = "data_pin"
CONF_FREQUENCY = "frequency"
CONF_RECEIVE = "receive"
CONF_RECEIVER_ID = "receiver_id"
CONF_ALLOW_OUT_OF_BAND = "allow_out_of_band"

rm4_rf_ns = cg.esphome_ns.namespace("rm4_rf")
RM4RF = rm4_rf_ns.class_("RM4RF", cg.Component, uart.UARTDevice)


def _mhz(value):
    value = cv.frequency(value) / 1e6
    if not 280.0 <= value < 480.0:
        raise cv.Invalid("frequency must be within 280-480 MHz (stock: 305-339.99 / 430-439.99 MHz)")
    return value


CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(RM4RF),
            cv.Required(CONF_DATA_PIN): pins.internal_gpio_input_pin_schema,
            cv.Optional(CONF_FREQUENCY, default="433.92MHz"): _mhz,
            cv.Optional(CONF_RECEIVE, default=True): cv.boolean,
            # Experimental: allow 280-480 MHz outside the stock bands (board RF matching is tuned for 315/433).
            cv.Optional(CONF_ALLOW_OUT_OF_BAND, default=False): cv.boolean,
            # remote_receiver on the same data pin: its interrupt is re-attached after every
            # transmission (LibreTiny's pinMode() on RTL8720C drops pin interrupts).
            cv.Optional(CONF_RECEIVER_ID): cv.use_id(remote_receiver.RemoteReceiverComponent),
        }
    )
    .extend(uart.UART_DEVICE_SCHEMA)
    .extend(cv.COMPONENT_SCHEMA)
)

FINAL_VALIDATE_SCHEMA = uart.final_validate_device_schema(
    "rm4_rf",
    baud_rate=115200,
    require_tx=True,
    require_rx=True,
    parity="EVEN",
    stop_bits=1,
    data_bits=8,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)
    pin = await cg.gpio_pin_expression(config[CONF_DATA_PIN])
    cg.add(var.set_data_pin(pin))
    cg.add(var.set_frequency(config[CONF_FREQUENCY]))
    cg.add(var.set_receive(config[CONF_RECEIVE]))
    cg.add(var.set_allow_out_of_band(config[CONF_ALLOW_OUT_OF_BAND]))
    if CONF_RECEIVER_ID in config:
        rx = await cg.get_variable(config[CONF_RECEIVER_ID])
        cg.add(var.set_receiver(rx))
