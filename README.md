# LomiriCraft

An independent, native Linux ARM64 launcher for Minecraft: Java Edition on Ubuntu Touch 24.04. Under development. Not an official Minecraft product. Not approved by or associated with Mojang or Microsoft.

LomiriCraft is designed for phones using Lomiri, Qt 5, Mir and an OpenGL ES 3.2 driver. The game runs on a Linux AArch64 JVM with matching LWJGL binaries. The project implements a single-window GLFW interface for Qt/Mir, a targeted desktop GL to GLES adapter and touch input. It uses no Android container, x86 instruction translation or remote game streaming.

## Account and distribution

The launcher requires a personal Microsoft account with a valid Java Edition entitlement and game profile. Sign-in uses the Microsoft device authorization flow, followed by Xbox Live, XSTS and Minecraft Services. The public application ID is not a secret. The launcher does not ask for passwords, store refresh tokens, offer unauthenticated accounts or include game binaries, textures or sounds. The new application needs approval from Mojang before sign-in can complete.

Files are downloaded from the original services to the user's device. Only use mods you trust. They execute with the permissions of your account.

- [Source and issues](https://github.com/SovaDevLabs/LomiriCraft)
- [Minecraft EULA](https://www.minecraft.net/eula)
- [Usage guidelines](https://www.minecraft.net/usage-guidelines)
- [Third-party application review](https://help.minecraft.net/hc/en-us/articles/16254801392141)
