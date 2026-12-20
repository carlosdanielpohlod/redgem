---
description: "Signing and notarizing RedGem's downloads: the accounts, certificates and secrets the release pipeline needs, and what it does until they exist."
---

# Signing the downloads

A release carries installers beside the plain downloads: a Windows installer
(`redgem-windows-x86_64-installer.exe`, NSIS), a Flatpak bundle
(`redgem-linux-x86_64.flatpak`) beside the Linux tarball and AppImage, and a disk image
(`redgem-macos-<arch>.dmg`) beside each Mac zip. None of them needs an account to build, and
the continuous integration builds and checks all of them on every release.

Signing is the part that needs accounts. The pipeline is ready for it and gated by secrets:
**with no secrets set, everything still builds and ships unsigned**, each signing step
warning on the run that it was skipped. Set the secrets below and the same release run signs
the Windows programs and installer, signs the Mac app with a Developer ID, notarizes it and
staples the ticket to the disk image. A half-finished setup (some secrets of a group set,
others missing) fails the run instead of quietly shipping unsigned.

Secrets go in the repository's *Settings → Secrets and variables → Actions → New repository
secret*, under exactly the names below. Prices here were checked in December 2026; check the
linked pages before buying, they change.

## Windows

What gets signed: the five programs in the zip, the installer, and the Windows player inside
the Linux download (`bin/runtimes/windows/redgem-player.exe`), so a game built for Windows is
signed too. Signing happens on Linux, where the Windows programs are packed, with
[jsign](https://ebourg.github.io/jsign/) (pinned by `tools/release/fetch_jsign.sh`), SHA-256
with a timestamp. Until a certificate exists, Windows shows a SmartScreen warning ("Windows
protected your PC") on first run of the installer and the programs.

Pick one of these ways to hold the key. The first that fits is the one to take:

### SignPath Foundation (free, for open source)

[SignPath Foundation](https://signpath.org/terms.html) signs open-source projects for free
with its own certificate, after an application and review. The project must be OSI-licensed
(RedGem is MIT), actively maintained, already released in the form to be signed, and the
repository's home page must carry a "Code signing policy" section with their attribution
line. Signing then happens on SignPath's service with a manual approval per release, through
their GitHub integration rather than the secrets below — wiring that in is a small change to
`release.yml` once the application is accepted, and the publisher Windows shows is SignPath
Foundation, not RedGem. This is the only free route; it is also the only one where the
certificate is not yours.

### A code-signing certificate in the cloud (paid, yours)

Since June 2023 a new OV (organization validation) certificate's key must live on a hardware
token or in the issuer's cloud HSM — there is no plain `.pfx` file to download any more.
Microsoft lists an OV certificate at roughly US$300–500 a year. The cloud offerings jsign
signs with directly, from CI, are:

- **SSL.com eSigner**: an OV certificate with cloud signing. Secrets:
  `WINDOWS_SIGNING_STORETYPE` = `ESIGNER`, `WINDOWS_SIGNING_STOREPASS` =
  `<ssl.com username>|<ssl.com password>`, `WINDOWS_SIGNING_KEYPASS` = the base64 TOTP
  secret eSigner shows when you enroll, `WINDOWS_SIGNING_ALIAS` = the credential id of the
  certificate.
- **Certum Code Signing in the Cloud** (SimplySign): `WINDOWS_SIGNING_STORETYPE` =
  `CERTUMCLOUD`, `WINDOWS_SIGNING_STOREPASS` = `<certum account email>|<one-time-password
  seed>` (the `secret` in the `otpauth://` link Certum gives for the authenticator app), and
  `WINDOWS_SIGNING_KEYSTORE` = the virtual card number when the account has several.
- **DigiCert KeyLocker** and the other services jsign lists work the same way: set
  `WINDOWS_SIGNING_STORETYPE` to jsign's name for the service and the remaining secrets to
  what [jsign's documentation](https://ebourg.github.io/jsign/) asks for it.

An OV certificate builds SmartScreen reputation as people download and run the signed files;
the first releases may still warn. (EV certificates skip that, and cost more; the cloud
services above sell them too.)

### Azure Artifact Signing (paid, not open to everyone)

Microsoft's own service (formerly Trusted Signing) is US$9.99 a month for the Basic tier
(5,000 signatures) on a paid Azure subscription, and its certificates are trusted by
SmartScreen from the start. But public-trust signing is only offered to organizations in the
United States, Canada, the European Union, the United Kingdom and a few other countries, and
to individual developers in the United States and Canada only — an individual elsewhere
cannot buy it today. If that changes, or the project signs as an organization that qualifies:
create the Artifact Signing account and certificate profile in the Azure portal, pass its
identity validation, give a service principal the *Code Signing Certificate Profile Signer*
role, and set `WINDOWS_SIGNING_STORETYPE` = `TRUSTEDSIGNING`, `WINDOWS_SIGNING_KEYSTORE` =
the endpoint host (such as `eus.codesigning.azure.net`), `WINDOWS_SIGNING_ALIAS` =
`<account name>/<certificate profile>`, `WINDOWS_SIGNING_STOREPASS` =
`<tenant id>|<client id>|<client secret>`.

### A .pfx file (only if you already have one)

If an exportable certificate file exists (issued before the token rule, or a test one):
`WINDOWS_SIGNING_STORETYPE` = `PKCS12`, `WINDOWS_SIGNING_KEYSTORE_BASE64` = the `.pfx` file
base64 (`base64 -w0 cert.pfx`), `WINDOWS_SIGNING_STOREPASS` = its password, and
`WINDOWS_SIGNING_ALIAS` when the file holds more than one certificate. A self-signed
certificate proves the pipeline (the packaging workflow signs with one on every change) but
Windows trusts it no more than no signature.

One optional secret applies to every choice: `WINDOWS_SIGNING_TSAURL` overrides the timestamp
server (DigiCert's by default; `none` signs with no timestamp, which shortens the signature's
life to the certificate's).

## macOS

What gets signed: `RedGem.app` and every program in it, with a Developer ID Application
identity under the hardened runtime (`tools/release/entitlements.plist` is what it may do:
the microphone, for voice input), and the disk image. Then both the disk image and the zip
are sent to Apple's notary service; the ticket is stapled to the disk image, and the app in
the zip is the same signed app, so Gatekeeper finds its ticket online. Until this is set up,
the app is ad hoc signed and macOS refuses it the first time (see [Install](install.md)).

What to create, in order:

1. **An Apple Developer Program membership**: US$99 a year (local price varies), as an
   individual or an organization, at
   [developer.apple.com/programs](https://developer.apple.com/programs/). There is no free
   route to Developer ID or notarization. Enrollment can take days; start it before the
   release that should be signed.
2. **A Developer ID Application certificate**: in the developer account's *Certificates,
   Identifiers & Profiles*, create one (only the account holder can). Download it, import it
   into a Mac's keychain, and export it with its private key as a `.p12` file with a
   password. Secrets: `MACOS_CERTIFICATE_P12_BASE64` = the `.p12` base64,
   `MACOS_CERTIFICATE_PASSWORD` = its password, `MACOS_SIGNING_IDENTITY` = the identity as
   `security find-identity -v -p codesigning` names it, such as
   `Developer ID Application: Your Name (TEAMID)`.
3. **An App Store Connect API key** for notarization: in App Store Connect, *Users and Access
   → Integrations → App Store Connect API*, create a key with the Developer role and download
   the `AuthKey_<id>.p8` file (it downloads once). Secrets: `MACOS_NOTARY_KEY_ID` = the
   key's id, `MACOS_NOTARY_ISSUER_ID` = the issuer id shown above the keys,
   `MACOS_NOTARY_KEY_P8_BASE64` = the `.p8` file base64.

The release run imports the certificate into a keychain of its own, signs, notarizes with
`notarytool --wait`, staples and validates. If notarization refuses, the run's log carries
Apple's reason; the usual ones are a missing hardened runtime or an unsigned program inside
the app, both of which `package_macos.sh` is written to prevent.

## Linux

Nothing to buy: the tarball and AppImage need no signature, and the Flatpak bundle is
installed from the release as it is:

```bash
flatpak install --user redgem-linux-x86_64.flatpak
flatpak run io.github.carlosdanielpohlod.redgem
```

The bundle names Flathub as where its freedesktop runtime comes from, so installing it
brings the runtime along. Publishing on Flathub itself is free and would make updates
automatic, but it is a submission with its own review (the manifest in
`tools/release/flatpak/` is the starting point, and Flathub builds from source, so the
manifest would change to build the engine there). The AppImage already updates itself
through AppImageUpdate.

## Every secret, in one place

| Secret | For |
| --- | --- |
| `WINDOWS_SIGNING_STORETYPE` | Windows signing on/off and which service (`PKCS12`, `ESIGNER`, `CERTUMCLOUD`, `TRUSTEDSIGNING`, ...) |
| `WINDOWS_SIGNING_KEYSTORE` | The service's endpoint or card number, when it has one |
| `WINDOWS_SIGNING_KEYSTORE_BASE64` | The `.pfx` file base64, for `PKCS12` |
| `WINDOWS_SIGNING_STOREPASS` | The `.pfx` password, or the service's credentials in its form |
| `WINDOWS_SIGNING_KEYPASS` | The key password or TOTP secret, when the service asks one |
| `WINDOWS_SIGNING_ALIAS` | The certificate's alias, profile or credential id |
| `WINDOWS_SIGNING_TSAURL` | Optional timestamp server override |
| `MACOS_CERTIFICATE_P12_BASE64` | The Developer ID certificate and key, `.p12` base64 |
| `MACOS_CERTIFICATE_PASSWORD` | The `.p12` password |
| `MACOS_SIGNING_IDENTITY` | `Developer ID Application: Name (TEAMID)` |
| `MACOS_NOTARY_KEY_ID` | The App Store Connect API key's id |
| `MACOS_NOTARY_ISSUER_ID` | The App Store Connect issuer id |
| `MACOS_NOTARY_KEY_P8_BASE64` | The `AuthKey_<id>.p8` file base64 |

## Checking it worked

On the first release run after setting secrets, the packing steps say what they signed
instead of warning that they skipped, and the Mac job's notarization step shows Apple's
acceptance. On a Windows machine, `signtool verify /pa /v redgem-windows-x86_64-installer.exe`
names the signer; on a Mac, `spctl --assess --type open --context context:primary-signature
redgem-macos-arm64.dmg` accepts it and `xcrun stapler validate` finds the ticket. Download
the draft's files and try them before publishing, as with any release.
