Scriptname RZG_SwitchQuest extends Quest

Weapon Property ModeSwitch Auto Const Mandatory

Event OnQuestInit()
    Actor pilot = Game.GetPlayer()
    If pilot && ModeSwitch
        RegisterForRemoteEvent(pilot, "OnItemEquipped")
        If pilot.GetItemCount(ModeSwitch) == 0
            pilot.AddItem(ModeSwitch, 1, True)
        EndIf
    EndIf
EndEvent

; Only the DLL changes flight mode. Releasing this item also works in gravity.
Event Actor.OnItemEquipped(Actor akSender, Form akBaseObject, ObjectReference akReference)
    If akBaseObject == ModeSwitch && akSender == Game.GetPlayer()
        akSender.UnequipItem(ModeSwitch, False, True)
    EndIf
EndEvent
