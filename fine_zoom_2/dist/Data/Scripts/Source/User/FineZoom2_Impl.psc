Scriptname FineZoom2_Impl extends Quest

Event OnControlDown(string control)
    If (control == "FZ2_ZoomIn_Hold")
        FineZoom2.ZoomInStart();
    ElseIf (control == "FZ2_ZoomOut_Hold")
        FineZoom2.ZoomOutStart();
    ElseIf (control == "FZ2_PitchZoom")
        FineZoom2.PitchZoomStart();
    ElseIf (control == "FZ2_PanZoom")
        FineZoom2.PanZoomStart();
    EndIf
EndEvent

Event OnControlUp(string control, float time)
    If (control == "FZ2_ZoomIn_Hold")
        FineZoom2.ZoomInEnd();
    ElseIf (control == "FZ2_ZoomOut_Hold")
        FineZoom2.ZoomOutEnd();
    ElseIf (control == "FZ2_PitchZoom")
        FineZoom2.PitchZoomEnd();
    ElseIf (control == "FZ2_PanZoom")
        FineZoom2.PanZoomEnd();
    EndIf
EndEvent