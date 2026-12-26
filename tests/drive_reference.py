"""Offline Decimal reference for examples/flat.drive only. No library or executable input."""
from decimal import Decimal as D, getcontext

getcontext().prec = 50
pi = D("3.1415926535897932384626433832795028841971693993751")
# Closed-form peak road speeds for the four engaged ratios of the test vehicle.
peak = {g: 30 * pi / ratio for g, ratio in [(0, 6), (2, 8), (3, 4), (4, 2)]}
full = {0: D("2.4"), 2: D(4), 3: D(2), 4: D(1)}  # reverse command is 80%
v = x = D(0)
gear = 1

for tick in range(1, 10001):
    before = gear
    if tick == 1:
        gear = 2
    elif tick == 8101:
        gear = 0
    elif tick <= 3600 and gear < 4 and 2 * v >= 3 * peak[gear]:
        gear += 1
    elif 3600 < tick <= 8100 and gear > 2 and v <= peak[gear - 1]:
        gear -= 1

    # Integrate the specific acceleration, free rolling and braking phases.
    drive = D(0)
    if tick <= 3600 or 8101 <= tick <= 9300:
        drive = full[gear] * (1 if v <= peak[gear] else 2 - v / peak[gear])
    loss = D("0.15") + v * v / 2000
    if 7201 <= tick <= 8100 or tick > 9300:
        loss += 6
    acc = drive - loss
    if v * 120 + acc <= 0:
        distance = v * v / (-2 * acc)
        end = D(0)
    else:
        distance = v / 120 + acc / 28800
        end = v + acc / 120
    direction = 1 if tick <= 8100 else -1
    x += direction * distance
    flags = (before != gear) + 2 * (v == 0 < end) + 4 * (end == 0 < v)
    v = end
    if flags or tick in {120, 3600, 7200, 8100, 9300, 10000}:
        rpm = max(D(720), v * 1800 / peak[gear])
        print(tick, gear, flags, round(x, 12), round(direction * v, 12), round(rpm, 12))
