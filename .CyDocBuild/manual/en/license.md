---
id: license
title: License and components
description: Understand library and documentation dependency scopes.
section: Reference
order: 90
revision: 2
next:
---

## CySigyr {#library}

CySigyr is distributed under the MIT License, copyright © 2026 MrMybal CyberAlien. Keep the complete `LICENSE` file with redistributed copies or substantial portions. The license grants use, modification and distribution subject to preserving its notice; it includes a warranty disclaimer. Read the full [license text](https://github.com/MrMybal/CySigyr/blob/main/LICENSE).

## Components {#components}

| Component | Terms | Scope |
| --- | --- | --- |
| [CySokl](https://github.com/MrMybal/CySokl) | [MIT](https://github.com/MrMybal/CySokl/blob/main/LICENSE) | Required C++ foundation |
| [CySkalyr](https://github.com/MrMybal/CySkalyr) | [MIT](https://github.com/MrMybal/CySkalyr/blob/main/LICENSE) | Optional package lookup, disabled by default |
| [CyKive](https://github.com/MrMybal/CyKive) | [MIT](https://github.com/MrMybal/CyKive/blob/main/LICENSE) | Optional package lookup, disabled by default |
| [CyInsightLib](https://github.com/MrMybal/CyInsightLib) | [MIT](https://github.com/MrMybal/CyInsightLib/blob/main/LICENSE) | Optional shared trace runtime (`CYSIGYR_TRACE`), disabled by default |
| [CyDoc 0.2.0](https://github.com/MrMybal/CyDoc) | MIT | This documentation reader and its generation tools |
| marked / PrismJS | MIT | Build-time Markdown compilation / syntax highlighting |

The complete documentation notices are in `DocData/THIRD_PARTY_NOTICES.txt` beside this reader. CyDoc and its JavaScript toolchain are not dependencies of the C++ runtime. The manual uses no optional media readers. Preserve additional notices supplied by dependencies in your own distribution.
