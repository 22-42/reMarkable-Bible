<img align="left" width="80" height="80" src="https://github.com/22-42/reMarkable-Bible/blob/7558dc481c3c963870b7ecd6f322f93c87a36d28/icon.png" alt="app icon">

# reMarkable-Bible 

🚧 Work in progress [AppLoad](https://github.com/asivery/rm-appload) bible applications for reMarkable
paper tablets.
Hats off to [Asivery](https://github.com/asivery) for his XOVI framework including Appload. 🔥

This is a students project ment to solidifying my C++ knowledge. Additionally I'm trying to figure out good practice for coding with AI without sacrificing my ability to think or the projects code quality, readability, clarity and structure.

## Contents 🗂️

- [x] **AI-Example**: example AppLoad app with a *QML frontend and a C++ backend* to understand the socket communication; based on the [Rust backend app](https://github.com/asivery/rm-appload/examples/appload/full) from Asiverys Appload AI cooked some fancy stuff I guess; including build scripts for PC-emulator, rM1/2 (armv7) and rMPP (aarch64); see [examples/appload-cpp-full/README.md](examples/appload-cpp-full/README.md) for details on apploads app architecture using C++
- [ ] **Human-Example**:
- [x] **src**: the bible app itself; architecture: bible modules in Zefania-XML format (loaded from the app's `modules/` folder), C++ backend, QML frontend; features: book/chapter/verse selection, translation selection, bookmarks, notes, search and splitscreen; see [src/README.md](src/README.md)
