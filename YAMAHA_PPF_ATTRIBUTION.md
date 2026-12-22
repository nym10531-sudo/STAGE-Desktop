# Yamaha voice template attribution

`Resources/YamahaVoiceTemplate.json` contains an adapted, silent voice definition
from **Scat Voices for Yamaha Expansion Manager (alpha)** by **Paul J. Drongowski**.

- Author and original release: https://sandsoftwaresound.net/scat-voices-yem-alpha/
- Original archive: https://sandsoftwaresound.net/wp-content/uploads/2015/09/ScatVoices_alpha.zip
- License: Creative Commons Attribution 4.0 International, https://creativecommons.org/licenses/by/4.0/
- License legal text: https://creativecommons.org/licenses/by/4.0/legalcode

Changes made for STAGE: removed all original sample references and keybanks;
retained a silent eight-element voice structure and one empty keybank prototype;
muted the elements; added attribution in the voice information fields; replaced
the pack icon with STAGE's existing app icon. No Scat Voices audio samples are
included. The template is loaded only to create a new voice from the user's audio.

`Scripts/generate_yamaha_template.py` reproduces this transformation from the
exact original PPF (SHA-256
`a296a92da041e2db837d507eec80668192c2eb4a7bca59307f1fcd42b9d5dcc7`).
The original archive SHA-256 is
`b9126640caec56cef4d939a786ef1220b216485c2055fb48c88d4b4784a1d362`.
The source archive itself and original audio are excluded from STAGE's source ZIP.

STAGE's bounded PPF/YTWV container writer is an independent implementation. A
byte-identical read/write check of the freely licensed original pack confirms
the container arrangement; it does not certify the newly generated voice XML,
Yamaha Expansion Manager acceptance or physical keyboard playback. Neither the
author nor Yamaha endorses this app.
