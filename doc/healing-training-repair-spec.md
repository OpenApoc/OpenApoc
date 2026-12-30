# Healing, training and repair

How the original X-COM: Apocalypse heals and trains X-COM staff and repairs X-COM craft. Worked
out from the patched GOG city program (`UFO2P.EXE`). This describes behaviour only, with no
original code. Addresses are those of the GOG program.

## Every half hour: progress (`0x6BD50`, `0x6BEC0`)

These steps run in the human city only.

1. **Who counts.** For each base, the game counts the staff who are at their home base, either in
   its building or in a craft docked there.
   - A wounded member of staff (health below maximum) is a patient, whatever their assignment.
   - A member of staff who is not wounded counts for the training area or psi-gym they are
     assigned to.
   - Staff away from their base are not counted and get nothing.
2. **Progress.** Each of them then gains progress:
   - patients gain healing progress of min(10, 10 x medical capacity / patients);
   - trainees gain physical or psi progress the same way, from the training area or psi-gym
     capacity.

   A medical bay, training area and psi-gym each hold 10. The division is an integer one: one bay
   with more than 100 patients gives nothing.
3. **Twice.** The step runs twice each half hour, so the most anyone gains is 40 an hour, or 960 a
   day.

## At midnight (`0x6C020`)

- **Healing.** Health rises by healing progress / 48, capped at the maximum, and the progress goes
  back to 0. Whatever is left over from the division is lost. So a lone patient in a medical bay
  heals 20 a day, and twenty patients sharing one bay heal 10 a day each.
- **Who trains.** Androids never train.
- **Physical training.** At 160 progress or more, the progress goes back to 0, and each stat is
  rolled once, with r a random number:
  - accuracy rises by 1 if r (0-99) < 96 - accuracy;
  - reactions, speed and strength each rise by 1 if r (0-99) >= the stat;
  - stamina rises by 1 if r (0-199) >= stamina;
  - maximum health rises by 1 (and current health with it) if r (0-99) >= maximum health.

  Below 160, the progress is kept for the next day. So there is at most one set of rolls a day.
- **Psi training.** At 160 progress or more, the progress goes back to 0, and three rolls follow
  in this order:
  - psi attack gains psi energy / 20 if r (0-99) < 3 x initial attack - attack, capped at 100;
  - psi defence does the same, capped at 99;
  - psi energy gains 1 if r (0-99) < 3 x initial energy - energy, capped at 100.

OpenApoc keeps stamina x 10, so its stamina roll is r (0-199) >= stamina / 10, and adds 10.

## Every hour: repair (`0x6CA40`)

This step runs in the human city only. For each base:

1. B is the number of finished vehicle repair bays.
2. V is the number of damaged X-COM craft docked at the base.
3. Each of those craft gains B x 12 / V health (integer division), at least 1 and at most 12.
4. "Vehicle Repaired: " and the craft's name is posted when a craft is whole.

Craft away from base get nothing, and **organisations' vehicles are never repaired**: they replace
their losses by buying new vehicles. OpenApoc's repair bay has capacity 12, so the bays' total
capacity is B x 12.

## What OpenApoc did instead

- **Healing and training were hourly and continuous.**
  - Healing was 0.8 health an hour at full capacity.
  - Training gave a set of rolls every 4 hours of training.
  - The rolls differed from the original's: stamina towards 2000 in steps of 20, and accuracy
    towards 100.
  - There were no psi caps.
  - Healing waited a day after a battle, which the original does not do.
- **Repair gave a flat amount.**
  - It went only to craft whose home was the base.
  - Organisations' vehicles got 12 an hour.
  - "Vehicle repaired" was never raised.
