# Add Nexus sign-in to the Download Manager

<!-- diataxis: how-to -->

Replace the pasted API key with a sign-in in the player's browser, through Nexus Mods' Single Sign-On (SSO). Start when
Nexus has registered the app and issued its slug. Until then the app keeps using a pasted personal key.

The player selects **Nexus account**, authorizes the app on nexusmods.com and returns to a connected app. The app
never asks for a Nexus password.

## 1. Get the slug

You need a slug only when others use the app. The [API policy](https://help.nexusmods.com/article/114-api-acceptable-use-policy)
allows a personal key for personal use and for a small group of testers.

Nexus staff issue the slug by email. There is no form.

### Prepare

- [ ] Test the current build with a personal key, on a free and a Premium account.
- [ ] Run `Build-Exe.ps1 -Zip`. It makes the ZIP to share in `bin`.
- [ ] Upload that ZIP and a ZIP of the source without its `bin` and `obj` folders, and get a link to each. The app is
  about 46 MB, which is too large for most email.
- [ ] Settle the name. The app sends `JedsDead HellForge Download Manager` to Nexus, and the policy asks that it stays
  the same.
- [ ] Check [logo.png](src/App/Assets/logo.png): 512 x 512 pixels, made for a dark background.

### Contact Nexus

- [ ] Send this to `support@nexusmods.com`, from the email address of your Nexus account. Attach `logo.png`.

```text
Subject: API application registration: JedsDead HellForge Download Manager

Hello,

I would like to register an application for the Nexus Mods API and receive a slug for Single Sign-On.

Name: JedsDead HellForge Download Manager
Description: A Windows app that checks a player's installed HellForge mods for updates on Nexus Mods
and installs the ones the player approves.
Nexus Mods account: <your Nexus username>
Test build (Windows x64, works with a personal API key): <link>
Source code: <link>
Logo: attached

How it uses the API:
- It sends requests only when the player connects, or checks, links or updates mods. It does not poll in the background.
- It reads mod and file details, looks up files by MD5, and asks for download links for Premium members.
- Other members download each file on its Nexus Mods page.
- The API key stays in Windows Credential Manager on the player's PC. There is no server.
- Each request sends Application-Name and Application-Version.

My questions:
1. Should a new desktop application use SSO or OAuth 2.0 with PKCE?
2. May a public build also accept a pasted personal API key?
3. How long does a sign-in request stay valid, and what does the server send when the user refuses?
4. Must Application-Name match the registered name or the slug?

Thank you,
<your name>
```

- [ ] Make the changes they ask for and send the new build in the same email thread.
- [ ] If nobody answers, reply in the same thread. The SSO demo also names the Nexus Mods Community Team as a contact.
- [ ] Write the slug and their answers in this file.

**Exit when** you have the slug and a written answer on SSO or OAuth. If the answer is OAuth, stop and replace steps 2
to 4 with their [OAuth guide](https://modding.wiki/en/api/oauth2-guide). Sign-in, requests and storage would then change.

## 2. Add the sign-in client

The protocol is in Nexus's [SSO demo](https://github.com/Nexus-Mods/sso-integration-demo). Read it again before starting.

| Step | What is exchanged |
|---|---|
| Connect | A WebSocket to `wss://sso.nexusmods.com` |
| App sends | `{"id": "<uuid>", "token": null, "protocol": 2}` |
| Nexus answers | `{"success": true, "data": {"connection_token": "..."}, "error": null}` |
| App opens the browser | `https://www.nexusmods.com/sso?id=<uuid>&application=<slug>` |
| Nexus answers after approval | `{"success": true, "data": {"api_key": "..."}, "error": null}` |

- [ ] Add an `INexusSignIn` interface to [Nexus.cs](src/Core/Nexus.cs). It takes a callback that opens the browser and a
  cancellation token, and returns the key.
- [ ] Add `NexusSignIn` to `src/Adapters`, using .NET's `ClientWebSocket`. No new package is needed.
- [ ] Put the slug in one constant. It is public, because it is part of the browser address.
- [ ] Create a new random UUID for each sign-in. Open the browser only after the connection token arrives.
- [ ] After a dropped connection, reconnect with the same UUID and the last connection token. Wait longer between tries
  and stop after a few.
- [ ] Limit the message size. Treat unreadable messages and `success: false` as failures the player can retry.
- [ ] End the wait after the time Nexus gives, or 10 minutes if they give none.
- [ ] Keep the UUID and connection token in memory only. Never log them, the messages or the key.

**Exit when** the client passes the tests in step 4 against a fake server.

## 3. Change the connect window

- [ ] Replace `KeyPrompt` in [Prompts.cs](src/App/Prompts.cs) with a prompt that says to finish in the browser. Give it
  **Open browser again** and **Cancel**. Update its template in [PromptTemplates.axaml](src/App/PromptTemplates.axaml).
- [ ] Change `AskForKeyAsync` in [MainViewModel.cs](src/App/MainViewModel.cs) to run the sign-in. Keep its rule that a key
  Nexus refuses is deleted.
- [ ] Bring the window to the front when the sign-in succeeds.
- [ ] Remove pasted keys from public builds. The API policy lists personal keys in a public app as unacceptable use. If
  they are useful for development, allow them in debug builds only.
- [ ] Store the new key under its own name in Windows Credential Manager. Delete the old personal key, so testers sign in
  once and no public build goes on using it.
- [ ] When Nexus stops accepting the key, offer the sign-in again. Players can revoke the app on their Nexus account page.
- [ ] Say in the **Disconnect** question that it removes the key from this PC, and that revoking is done on Nexus.

Checking, downloading, updating and restoring do not change: SSO also gives an API key, sent as it is now.

## 4. Test it

Automated, with a fake server and no real account:

- [ ] A sign-in opens the right address once and returns the key.
- [ ] A dropped connection resumes with the same UUID and token, without a second browser page.
- [ ] Cancel, timeout, no network, a refusal and an unreadable message each end with a clear message and no saved key.
- [ ] A key that Nexus then refuses is not kept.
- [ ] The log holds no UUID, connection token or key.
- [ ] A tester's stored personal key is removed.

By hand, with the real slug:

- [ ] Sign in while logged in to Nexus in the browser, and while logged out.
- [ ] Sign in with a free and a Premium account, then check and update a mod with each.
- [ ] Revoke the app on Nexus, check for updates and sign in again.

**Exit when** both lists pass and both repository lints are clean.

## 5. Release it

- [ ] Update the connect steps and the personal key note in the [README](README.md).
- [ ] Raise the version in `Directory.Build.props`. The app sends it to Nexus with each request.
- [ ] Confirm the published EXE holds the slug and no API key.
- [ ] Send Nexus the final build if they asked to see it.
