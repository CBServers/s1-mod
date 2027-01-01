# S1x/s1-mod: A Modded Client

This is a client modification for S1!  
Developed by X Labs and [AlterWare](https://alterware.dev).  
This is a fork of S1x/[s1-mod](https://git.alterware.dev/alterware/s1-mod) with added CB patches.  
Big thanks to all the contributors.              
Join us on [Discord](https://cbservers.xyz/discord) for support.  
Follow the original project on [GitHub](https://github.com/alterware) or [Twitter](https://x.com/alterwaredev).

NOTE: This fork is not affiliated with or endorsed by AlterWare or X Labs. Please do not bug original client maintainers with support requests in regards to this fork.

## Changes
- Add CB Launcher friends to the in-game friends list, with invites and joining
- Add parties that stay together through lobbies, matches and servers, with privacy settings
- Let friends join private matches without port forwarding (NAT hole punching)
- Show your game on Discord through CB Launcher, with invites and join requests
- Support the 2026 Steam game files
- Bring back supply drops and the armory, with drops earned by playing
- Add master server list dvar (`masterServers`), or a single one with `masterServerIP` & `masterServerPort`
- Add language selection with `localization.txt`
- Add custom texture support with "images" folder (from OG S1x)
- Add OG MW2 mechanics with `pm_improvedMechanics` dvar (thanks to plugwalker47)
- Add dvar to turn off out of bounds barriers (`bg_disableBarrierClips`)
- Add GSC methods for IO, and "say/say_team" chat notifies
- Fix killcam slowdown (thanks to Joelrau h1 fix)
- Remove in-game branding by default (`ui_showBranding`)
- Use shared CB GUID keys

## Build
- Install [Visual Studio 2022][vs-link] and enable `Desktop development with C++`
- Install [Premake5][premake5-link] and add it to your system PATH
- Clone this repository using [Git][git-link]
- Update the submodules using ``git submodule update --init --recursive``
- Run Premake with the option ``premake5 vs2022`` (Visual Studio 2022). No other build systems are supported.
- Build project via solution file in `build\s1-mod.sln`.

Only the x64 platform is supported. Do not attempt to build for Windows ARM 64 or Win32.

### Premake arguments

| Argument                    | Description                                    |
|:----------------------------|:-----------------------------------------------|
| `--copy-to=PATH`            | Optional, copy the EXE to a custom folder after build, define the path here if wanted. |
| `--dev-build`               | Enable development builds of the client. |

## Disclaimer

This software has been created purely for the purposes of
academic research. It is not intended to be used to attack
other systems. Project maintainers are not responsible or
liable for misuse of the software. Use responsibly.

[premake5-link]:          https://premake.github.io
[git-link]:               https://git-scm.com
[vs-link]:                https://visualstudio.microsoft.com/vs
[cla-link]:               https://alterware.dev/cla
