# Targets, not assertions about the shape of the delivery trigger.
# Last coordinate controls the point to start braking.
SWEEPS = ((0, -6), (0, 5), (-2, 5), (2, 5), (-4, 5), (4, 5), (-6, 5), (6, 5),
          (0, -2.5), (-3, 5), (3, 5), (0, 0))

# Independent check from the most recent trip, including one short stop
# on the correct side and approaches very near the lateral boundary.
VALIDATION = ((2,-13), (-2.5,3), (2.5,3), (-1,3), (1,3), (-.5,3),
              (.5,3), (0,3), (-3.5,3), (3.5,3), (1.5,-4), (-1.5,-4))
