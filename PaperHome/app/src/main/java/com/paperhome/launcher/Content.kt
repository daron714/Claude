package com.paperhome.launcher

import android.content.Context
import android.content.Intent

/** A book shown on the shelf / in the library. */
data class Book(val title: String, val author: String)

object Content {
    // Placeholder library. Later this can be replaced by scanning a Books folder;
    // for now it's an editable list so the UI is real and complete.
    val books = listOf(
        Book("The Shadow of the Wind", "Carlos Ruiz Zafón"),
        Book("Pachinko", "Min Jin Lee"),
        Book("Project Hail Mary", "Andy Weir"),
        Book("The Overstory", "Richard Powers"),
        Book("Klara and the Sun", "Kazuo Ishiguro"),
        Book("Piranesi", "Susanna Clarke"),
        Book("The Name of the Wind", "Patrick Rothfuss"),
        Book("Dune", "Frank Herbert"),
        Book("Normal People", "Sally Rooney"),
        Book("The Goldfinch", "Donna Tartt"),
        Book("Circe", "Madeline Miller"),
        Book("A Gentleman in Moscow", "Amor Towles"),
        Book("The Secret History", "Donna Tartt"),
        Book("Educated", "Tara Westover"),
        Book("Cloud Atlas", "David Mitchell")
    )

    // EDIT ME: preferred reader apps, tried in order. "Continue", shelf covers, and
    // the library all open the first one that's installed.
    val readerPackages = listOf(
        "org.koreader.launcher", // KOReader
        "com.onyx.kreader",      // Boox NeoReader
        "com.foobnix.pdf.reader",// Librera
        "com.amazon.kindle"      // Kindle
    )
}

/** Launch the first installed app from [packages]; no-op if none are present. */
fun openFirstInstalled(context: Context, packages: List<String>) {
    val pm = context.packageManager
    for (p in packages) {
        val intent = pm.getLaunchIntentForPackage(p)
        if (intent != null) {
            intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            context.startActivity(intent)
            return
        }
    }
}
