# Zero-G Mode Switch 1.1.17

This optional controller shortcut uses the same files as 1.1.16. If you already have that radio, just update Real Zero G Movement to 1.1.17. The main mod requires SFSE and Address Library. It uses Starfield's Device01 model.

1. Close Starfield. Install the main movement update first.
2. Install the switch ZIP with your mod manager. Enable RealZeroGSwitch.esm. Its matching RealZeroGSwitch - Main.ba2 must be in the same Data folder. No loose script or extra mesh is needed.
3. Launch through SFSE. Load a separate test save and look under Inventory > Weapons for **Zero-G Mode Switch**. The quest checks for the item once when it first starts. If you drop it, it stays out of your inventory on subsequent loads.
4. Favorite it. With your usual gun and grenade equipped, select the switch in zero G. With Real Zero G Movement 1.1.17, each fresh entry starts with normal strafing. Select the switch once for free rotation and again to lock the current angle and strafe. Reloading a save restores its recorded mode and view. The switch releases automatically and can be reused. When using Inventory, close the menu to resume movement.

The switch uses the OTHER equipment slot. Its script only unequips the switch. It leaves movement unchanged outside zero G. The F8 shortcut remains available. No controller remapping or INI changes are required.

Keep the ESM and BA2 together. For a clean rollback, disable the add-on with your manager and return to a save from before enabling it.
