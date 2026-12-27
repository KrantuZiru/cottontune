# Licences of the voice changer's parts

Checked 2026-12-26 in each project's own LICENSE file. HSVC, SpIn and RMVPE: 2026-12-27, SpIn and RMVPE from their pages' labels.

| Part | Licence |
|---|---|
| RVC model code (RVC-Project) | MIT |
| Applio code, used for exporting only | MIT |
| ContentVec code | MIT. No separate statement was found for its trained weights |
| HSVC 5.1.0 (AI Hispano) | MIT. `src/voice/hsvc_hear.cpp` and `src/voice/hsvc_sing.cpp` are written after its code |
| SpIn v2, which hears the words for HSVC voices | The code (vectominist/spin) and the download page (dr87/spinv2_rvc) are marked MIT. No separate statement was found for its trained weights |
| RMVPE, which hears the tune for HSVC voices | The code (Dream-High/RMVPE) is marked Apache-2.0, and a page that shares the weights (lj1995/VoiceConversionWebUI) MIT. No separate statement was found for its trained weights |
| ONNX Runtime | MIT. Its headers and licence are in `third_party/onnxruntime` |
| DirectML (Microsoft.AI.DirectML) | Microsoft's own licence, read 2026-12-26 (version 1.15.4). `DirectML.dll` may be copied and shared as part of an app that runs on Windows, not on its own. The licence says it may send Microsoft usage information |

SpIn v2 and RMVPE are not in the download. When someone presses **Add HSVC parts**, the app fetches both from the Applio page on Hugging Face (IAHispano/Applio), checks that they are the expected files, and rearranges their numbers on that PC.

Their licence texts are in `third_party/licences`, and come with the download. The download also has four Visual C++ runtime files, which Microsoft lets apps bring along, and the app is built with MinGW-w64.

Not used: the fumiama fork of RVC (AGPL-3.0).
