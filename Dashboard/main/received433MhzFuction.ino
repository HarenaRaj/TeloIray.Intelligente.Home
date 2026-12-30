void initializeReception(int bound, int pin)
{
    // Pins choisies AVANT vw_setup() : par défaut VirtualWire prend
    // les pins 10 (PTT) et 11 (RX), réservées à la liaison ESP32.
    vw_set_rx_pin(pin);
    vw_set_ptt_pin(9);  // libre (l'Uno n'émet pas en radio)
    vw_set_tx_pin(12);  // libre
    vw_setup(bound);
    vw_rx_start();
}

char getReceivedData()
{
    uint8_t buf[VW_MAX_MESSAGE_LEN];
    uint8_t buflen = VW_MAX_MESSAGE_LEN;
    if (vw_get_message(buf, &buflen))
    {
        int i;
        digitalWrite(13, true);
        delay(100);
        digitalWrite(13, false);
        delay(100);
        return buf[0];
    }
    return ' ';
}