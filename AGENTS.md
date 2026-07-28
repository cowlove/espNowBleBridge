# Project constraints

- This is a passive accessory to safety-critical autotrim/winglevlr systems.
- Never add ESP-NOW transmission, BLE write characteristics, remote commands,
  pairing that changes the airplane systems, or channel scanning.
- Preserve complete physical ESP-NOW packets and timestamp them immediately in
  the receive callback. BLE delay is acceptable; silent ESP-NOW loss is not.
- Test RF coexistence and packet gaps before any flight use.
- AI-generated commits include `AI generated` in the commit message.
