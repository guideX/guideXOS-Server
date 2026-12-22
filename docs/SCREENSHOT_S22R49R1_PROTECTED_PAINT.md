# Screenshot validation investigation

The saved S22R49 FXSAVE clear frame contains zero pixels of the pen color in
the rectangle tested by the recorded predicate. Replaying that predicate on
the saved frame passes. The recorded failure and saved frame therefore
disagree. The available evidence does not establish the precise historical
cause or prove a capture-timing defect.

The earlier screenshot helper moved the software cursor 24 pixels before
capture. Its cursor remained over the canvas in the saved frames. Comparing
the initial and clear images shows cursor-shaped differences. The cursor uses
black and white pixels, so those differences alone do not explain the
recorded foreground-color assertion failure.

The updated helper moves the cursor outside the window and waits before
capture. Clear is checked against the initial canvas pixel by pixel. The
guest scenarios also check both legs of a connected stroke, an untouched
region, eraser locality, clipping at the window edge, independent marks,
focus routing and exposure after movement. No kernel or application runtime
change was made for this investigation.

The original frame hashes, replay result and difference bounds are recorded
in `evidence/s22r49r1/screenshot-investigation.json`. The earlier evidence
remains in the S22R49 delivery.
