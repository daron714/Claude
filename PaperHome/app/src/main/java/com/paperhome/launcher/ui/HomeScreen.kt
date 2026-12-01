package com.paperhome.launcher.ui

import android.content.Context
import android.content.res.Configuration
import android.os.BatteryManager
import android.text.format.DateFormat
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.pager.HorizontalPager
import androidx.compose.foundation.pager.rememberPagerState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.paperhome.launcher.AppInfo
import com.paperhome.launcher.AppRepository
import com.paperhome.launcher.Book
import com.paperhome.launcher.Content
import com.paperhome.launcher.openFirstInstalled
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import java.util.Calendar

private val Shape = RoundedCornerShape(15.dp)
private val CoverShape = RoundedCornerShape(5.dp)

@Composable
fun HomeScreen() {
    val context = LocalContext.current

    val apps by produceState(initialValue = emptyList<AppInfo>(), context) {
        value = AppRepository.loadApps(context)
    }

    var time by remember { mutableStateOf("") }
    var date by remember { mutableStateOf("") }
    var battery by remember { mutableStateOf(readBattery(context)) }
    LaunchedEffect(Unit) {
        while (true) {
            val now = Calendar.getInstance()
            val is24 = DateFormat.is24HourFormat(context)
            time = DateFormat.format(if (is24) "HH:mm" else "h:mm", now).toString()
            date = DateFormat.format("EEEE, d MMM", now).toString()
            battery = readBattery(context)
            delay(10_000)
        }
    }

    var showLibrary by remember { mutableStateOf(false) }
    val pagerState = rememberPagerState(pageCount = { 2 })
    val scope = rememberCoroutineScope()

    // Back never exits the launcher; it closes the library or returns to page 0.
    BackHandler(enabled = showLibrary || pagerState.currentPage != 0) {
        if (showLibrary) showLibrary = false
        else scope.launch { pagerState.animateScrollToPage(0) }
    }

    Surface(Modifier.fillMaxSize(), color = Paper) {
        Box(Modifier.fillMaxSize()) {
            HorizontalPager(state = pagerState, modifier = Modifier.fillMaxSize()) { page ->
                if (page == 0) {
                    Dashboard(time, date, battery, onOpenLibrary = { showLibrary = true })
                } else {
                    AppsPage(apps, onLaunch = { AppRepository.launch(context, it) })
                }
            }
            PageDots(
                pagerState.currentPage, 2,
                Modifier.align(Alignment.BottomCenter).padding(bottom = 10.dp)
            )
            if (showLibrary) {
                LibraryOverlay(
                    onClose = { showLibrary = false },
                    onOpenBook = {
                        openFirstInstalled(context, Content.readerPackages)
                        showLibrary = false
                    }
                )
            }
        }
    }
}

private fun readBattery(context: Context): Int {
    val bm = context.getSystemService(Context.BATTERY_SERVICE) as? BatteryManager
    val lvl = bm?.getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY) ?: -1
    return if (lvl in 0..100) lvl else 0
}

/* ----------------------------- dashboard ----------------------------- */

@Composable
private fun Dashboard(time: String, date: String, battery: Int, onOpenLibrary: () -> Unit) {
    val context = LocalContext.current
    val landscape = LocalConfiguration.current.orientation == Configuration.ORIENTATION_LANDSCAPE
    val recent = Content.books.take(5)
    val openReader = { openFirstInstalled(context, Content.readerPackages) }

    if (!landscape) {
        Column(
            Modifier.fillMaxSize().padding(horizontal = 20.dp).padding(top = 26.dp, bottom = 40.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            ClockTile(time, date, battery)
            ContinueTile(onClick = openReader)
            ShelfTile(recent, onAll = onOpenLibrary, onOpen = openReader)
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                WeatherTile(Modifier.weight(1f))
                DeviceTile(Modifier.weight(1f), battery)
            }
            StreakTile()
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                NoteTile(Modifier.weight(1f), onClick = openReader)
                NextTile(Modifier.weight(1f))
            }
        }
    } else {
        Row(
            Modifier.fillMaxSize().padding(horizontal = 20.dp).padding(top = 22.dp, bottom = 40.dp),
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Column(Modifier.weight(1f).fillMaxHeight(), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                ClockTile(time, date, battery)
                ContinueTile(onClick = openReader)
                ShelfTile(recent, onAll = onOpenLibrary, onOpen = openReader)
            }
            Column(Modifier.weight(1f).fillMaxHeight(), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    WeatherTile(Modifier.weight(1f))
                    DeviceTile(Modifier.weight(1f), battery)
                }
                StreakTile()
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    NoteTile(Modifier.weight(1f), onClick = openReader)
                    NextTile(Modifier.weight(1f))
                }
            }
        }
    }
}

/* ----------------------------- tiles ----------------------------- */

@Composable
private fun Tile(
    modifier: Modifier = Modifier,
    onClick: (() -> Unit)? = null,
    content: @Composable ColumnScope.() -> Unit
) {
    var m = modifier
        .border(1.dp, Line, Shape)
        .background(Color.White, Shape)
    if (onClick != null) {
        m = m.clickable(
            interactionSource = remember { MutableInteractionSource() },
            indication = null, onClick = onClick
        )
    }
    Column(m.padding(14.dp), content = content)
}

@Composable
private fun Label(text: String, color: Color = Ink3) {
    Text(
        text.uppercase(), color = color, fontSize = 10.5.sp,
        letterSpacing = 1.6.sp, fontWeight = FontWeight.Medium
    )
}

@Composable
private fun ClockTile(time: String, date: String, battery: Int) {
    Tile {
        Row(
            Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            Column {
                Text(time, fontFamily = FontFamily.Serif, fontSize = 46.sp, color = Ink)
                Spacer(Modifier.height(2.dp))
                Label(date)
            }
            Column(horizontalAlignment = Alignment.End) {
                Text("HD refresh", color = Ink2, fontSize = 12.sp)
                Text("Wi-Fi · $battery%", color = Ink2, fontSize = 12.sp)
            }
        }
    }
}

@Composable
private fun ContinueTile(modifier: Modifier = Modifier, onClick: () -> Unit) {
    Tile(modifier.fillMaxWidth(), onClick = onClick) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Cover()
            Spacer(Modifier.width(12.dp))
            Column(Modifier.weight(1f)) {
                Label("Continue", Accent)
                Text("The Shadow of the Wind", fontFamily = FontFamily.Serif, fontSize = 20.sp, color = Ink)
                Text("Chapter 14 · 23 min left", color = Ink3, fontSize = 12.5.sp)
                Spacer(Modifier.height(8.dp))
                ProgressBar(0.62f)
            }
        }
    }
}

@Composable
private fun Cover() {
    Box(
        Modifier.height(64.dp).aspectRatio(0.72f).clip(CoverShape)
            .border(1.dp, Line, CoverShape).background(Color(0xFFEAE4D6))
    ) {
        Box(Modifier.fillMaxHeight().width(3.dp).background(Accent))
    }
}

@Composable
private fun ProgressBar(fraction: Float) {
    Box(Modifier.fillMaxWidth().height(4.dp).clip(RoundedCornerShape(2.dp)).background(Line)) {
        Box(Modifier.fillMaxWidth(fraction).height(4.dp).background(Accent))
    }
}

@Composable
private fun ShelfTile(recent: List<Book>, onAll: () -> Unit, onOpen: () -> Unit) {
    Tile {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Label("Reading")
            Text(
                "All books ›", color = Accent, fontSize = 12.sp, fontWeight = FontWeight.SemiBold,
                modifier = Modifier.clickable(
                    interactionSource = remember { MutableInteractionSource() },
                    indication = null, onClick = onAll
                )
            )
        }
        Spacer(Modifier.height(9.dp))
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            recent.forEach { _ -> MiniCover(onOpen) }
        }
    }
}

@Composable
private fun MiniCover(onClick: () -> Unit) {
    Box(
        Modifier.height(64.dp).aspectRatio(0.72f).clip(CoverShape)
            .border(1.dp, Line, CoverShape).background(Color(0xFFF1EBDD))
            .clickable(
                interactionSource = remember { MutableInteractionSource() },
                indication = null, onClick = onClick
            )
    ) {
        Box(Modifier.fillMaxHeight().width(3.dp).background(Accent))
    }
}

@Composable
private fun WeatherTile(modifier: Modifier = Modifier) {
    Tile(modifier) {
        Label("Weather")
        Spacer(Modifier.height(6.dp))
        Text("7°", fontFamily = FontFamily.Serif, fontSize = 34.sp, color = Ink)
        Text("Overcast", color = Ink2, fontSize = 12.5.sp)
        Text("H 9° · L 2°", color = Ink3, fontSize = 11.5.sp)
    }
}

@Composable
private fun DeviceTile(modifier: Modifier = Modifier, battery: Int) {
    Tile(modifier) {
        Label("Device")
        Spacer(Modifier.height(6.dp))
        Text("$battery%", fontFamily = FontFamily.Serif, fontSize = 34.sp, color = Ink)
        Text("41.2 GB free", color = Ink2, fontSize = 12.5.sp)
        Text("Battery · Storage", color = Ink3, fontSize = 11.5.sp)
    }
}

@Composable
private fun StreakTile(modifier: Modifier = Modifier) {
    Tile(modifier) {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Label("Reading streak")
            Label("18 pages today", Accent)
        }
        Text("12 days", fontFamily = FontFamily.Serif, fontSize = 26.sp, color = Ink)
        Spacer(Modifier.height(8.dp))
        Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
            repeat(14) { i ->
                Box(
                    Modifier.width(9.dp).height(14.dp).clip(RoundedCornerShape(2.dp))
                        .background(if (i >= 2) Accent else Line)
                )
            }
        }
    }
}

@Composable
private fun NoteTile(modifier: Modifier = Modifier, onClick: () -> Unit) {
    Tile(modifier, onClick = onClick) {
        Label("Quick note")
        Spacer(Modifier.height(7.dp))
        Text(
            "Finish ch. 15 before book club Thu. Return the Zafón by the 9th.",
            color = Ink, fontSize = 13.5.sp
        )
    }
}

@Composable
private fun NextTile(modifier: Modifier = Modifier) {
    Tile(modifier) {
        Label("Up next")
        Spacer(Modifier.height(6.dp))
        Text("10:30 — Standup", fontFamily = FontFamily.Serif, fontSize = 18.sp, color = Ink)
        Text("Team sync · 30 min", color = Ink3, fontSize = 12.sp)
    }
}

/* ----------------------------- apps page ----------------------------- */

@Composable
private fun AppsPage(apps: List<AppInfo>, onLaunch: (String) -> Unit) {
    val landscape = LocalConfiguration.current.orientation == Configuration.ORIENTATION_LANDSCAPE
    var query by remember { mutableStateOf("") }
    val shown = remember(apps, query) {
        if (query.isBlank()) apps
        else apps.filter { it.label.contains(query, ignoreCase = true) }
    }

    Column(
        Modifier.fillMaxSize().padding(horizontal = 20.dp).padding(top = 20.dp, bottom = 40.dp)
    ) {
        OutlinedTextField(
            value = query,
            onValueChange = { query = it },
            singleLine = true,
            placeholder = { Text("Search apps", color = Ink3) },
            modifier = Modifier.fillMaxWidth()
        )
        Spacer(Modifier.height(14.dp))
        LazyVerticalGrid(
            columns = GridCells.Fixed(if (landscape) 6 else 4),
            modifier = Modifier.weight(1f).fillMaxWidth(),
            verticalArrangement = Arrangement.spacedBy(16.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            items(shown) { app ->
                AppTile(app.label) { onLaunch(app.packageName) }
            }
        }
    }
}

@Composable
private fun AppTile(label: String, onClick: () -> Unit) {
    Column(
        horizontalAlignment = Alignment.CenterHorizontally,
        modifier = Modifier.clickable(
            interactionSource = remember { MutableInteractionSource() },
            indication = null, onClick = onClick
        )
    ) {
        Box(
            Modifier.size(52.dp).clip(RoundedCornerShape(13.dp))
                .border(1.dp, Line, RoundedCornerShape(13.dp)).background(Color.White),
            contentAlignment = Alignment.Center
        ) {
            Text(label.take(1), fontFamily = FontFamily.Serif, fontSize = 24.sp, color = Ink)
        }
        Spacer(Modifier.height(7.dp))
        Text(label, fontSize = 11.5.sp, color = Ink2, maxLines = 1, overflow = TextOverflow.Ellipsis)
    }
}

/* ----------------------------- library ----------------------------- */

@Composable
private fun LibraryOverlay(onClose: () -> Unit, onOpenBook: () -> Unit) {
    val landscape = LocalConfiguration.current.orientation == Configuration.ORIENTATION_LANDSCAPE
    Surface(Modifier.fillMaxSize(), color = Paper) {
        Column(Modifier.fillMaxSize().padding(horizontal = 20.dp).padding(top = 22.dp, bottom = 10.dp)) {
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                Column {
                    Text("All Books", fontFamily = FontFamily.Serif, fontSize = 28.sp, color = Ink)
                    Label("${Content.books.size} books")
                }
                Box(
                    Modifier.size(34.dp).clip(RoundedCornerShape(17.dp))
                        .border(1.dp, Line, RoundedCornerShape(17.dp))
                        .clickable(
                            interactionSource = remember { MutableInteractionSource() },
                            indication = null, onClick = onClose
                        ),
                    contentAlignment = Alignment.Center
                ) {
                    Text("✕", color = Ink2, fontSize = 15.sp)
                }
            }
            Spacer(Modifier.height(14.dp))
            LazyVerticalGrid(
                columns = GridCells.Fixed(if (landscape) 5 else 3),
                modifier = Modifier.weight(1f).fillMaxWidth(),
                verticalArrangement = Arrangement.spacedBy(16.dp),
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                items(Content.books) { book ->
                    BookCard(book, onOpenBook)
                }
            }
        }
    }
}

@Composable
private fun BookCard(book: Book, onClick: () -> Unit) {
    Column(
        Modifier.clickable(
            interactionSource = remember { MutableInteractionSource() },
            indication = null, onClick = onClick
        )
    ) {
        Box(
            Modifier.fillMaxWidth().aspectRatio(0.72f).clip(CoverShape)
                .border(1.dp, Line, CoverShape).background(Color(0xFFF4EEE0))
        ) {
            Box(Modifier.fillMaxHeight().width(3.dp).background(Accent))
            Text(
                book.title, fontFamily = FontFamily.Serif, fontSize = 10.sp, color = Ink2,
                maxLines = 5, overflow = TextOverflow.Ellipsis,
                modifier = Modifier.padding(start = 11.dp, top = 8.dp, end = 7.dp)
            )
        }
        Spacer(Modifier.height(6.dp))
        Text(book.title, fontSize = 11.5.sp, color = Ink, maxLines = 1, overflow = TextOverflow.Ellipsis)
        Text(book.author, fontSize = 10.5.sp, color = Ink3, maxLines = 1, overflow = TextOverflow.Ellipsis)
    }
}

/* ----------------------------- paging ----------------------------- */

@Composable
private fun PageDots(current: Int, count: Int, modifier: Modifier) {
    Row(modifier, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        repeat(count) { i ->
            val on = i == current
            Box(
                Modifier.height(7.dp).width(if (on) 20.dp else 7.dp)
                    .clip(RoundedCornerShape(4.dp))
                    .background(if (on) Ink else Line)
            )
        }
    }
}
