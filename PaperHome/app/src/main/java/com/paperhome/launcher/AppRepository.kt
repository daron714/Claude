package com.paperhome.launcher

import android.content.Context
import android.content.Intent

/** A launchable app: its display name and package id. */
data class AppInfo(val label: String, val packageName: String)

/** Reads the list of installed, launchable apps and launches them. */
object AppRepository {

    fun loadApps(context: Context): List<AppInfo> {
        val pm = context.packageManager
        val mainLauncher = Intent(Intent.ACTION_MAIN, null).apply {
            addCategory(Intent.CATEGORY_LAUNCHER)
        }
        val self = context.packageName

        return pm.queryIntentActivities(mainLauncher, 0)
            .asSequence()
            .map { resolveInfo ->
                AppInfo(
                    label = resolveInfo.loadLabel(pm).toString(),
                    packageName = resolveInfo.activityInfo.packageName
                )
            }
            .filter { it.packageName != self }          // don't list ourselves
            .distinctBy { it.packageName }               // collapse multi-activity apps
            .sortedBy { it.label.lowercase() }
            .toList()
    }

    fun launch(context: Context, packageName: String) {
        val launchIntent = context.packageManager
            .getLaunchIntentForPackage(packageName) ?: return
        launchIntent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        context.startActivity(launchIntent)
    }
}
