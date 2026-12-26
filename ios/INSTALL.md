# Put Desk Widgets on your iPhone

You need your Mac, your iPhone and its cable. Allow about an hour the first time, mostly waiting for Xcode to download.

## 1. Install Xcode (once)
1. On the Mac, open the **App Store**, search for **Xcode** and click **Get**. It is free and large, so have 40 GB or more free.
2. Open Xcode once. Accept the terms, and if it asks which platforms to install, tick **iOS**.

## 2. Get the project
1. Open this project's page on GitHub and choose the branch **claude/sweet-einstein-xbp0n5**.
2. Click the green **Code** button, then **Download ZIP**. Double-click the ZIP to unpack it.
3. Open the **ios** folder and double-click **DeskWidgets.xcodeproj**.

## 3. Add your Apple account (once)
1. In Xcode, open **Xcode > Settings > Accounts** (it may be called **Apple Accounts**).
2. Click **+** and sign in with your Apple Account. A free account works for trying it out.

## 4. Tell Xcode the app is yours (once)
1. Click the blue **DeskWidgets** icon at the top of the left column.
2. Under **Targets**, click **DeskWidgets**, then the **Signing & Capabilities** tab.
3. For **Team**, choose your name.
4. Do the same for the target **WidgetsExtension**.
5. If Xcode says the name is taken: in the left column open **DeskWidgets.xcconfig** and change the letters at the end of the `DW_ID` line to anything else.

## 5. Install it
1. Connect the iPhone with the cable, unlock it, and tap **Trust**.
2. On the iPhone, open **Settings > Privacy & Security > Developer Mode**, turn it on, and let the phone restart. If you can't see it, do the next step first, then look again.
3. At the top of the Xcode window, click the device name and choose your iPhone.
4. Click the **Run** button (the triangle) and wait.
5. If the iPhone says the developer is not trusted: open **Settings > General > VPN & Device Management**, tap your account, then **Trust**.
6. Open **Desk Widgets** once and allow location and calendar on the Weather and Calendar screens.

## 6. Add your Google Calendar
On the iPhone: **Settings > Apps > Calendar > Calendar Accounts > Add Account > Google**. Sign in and leave **Calendars** on.

## 7. Add the widgets
1. Touch and hold an empty part of the Home Screen.
2. Tap **Edit**, then **Add Widget**, and search for **Desk Widgets**.
3. Swipe to the widget and size you want, then tap **Add Widget**.
4. For a different look on one widget: touch and hold it, tap **Edit Widget**, then choose a look. If the widget doesn't change, open the app, tap that widget's card, and choose a **Look** near the bottom.

## Free Apple account or paid membership
| | Free account | Paid membership |
|---|---|---|
| Price | Nothing | About $99 a year |
| How long the app works | 7 days, then repeat step 5 | About a year |
| Your own apps on the phone at once | 3 | No such limit |

When the 7 days are over the app won't open and the widgets stop. Your settings stay if you install over the top without deleting the app.
