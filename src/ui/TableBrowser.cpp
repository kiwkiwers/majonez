#include "TableBrowser.h"
#include "../PluginProcessor.h"
#include "../UserSettings.h"

namespace mz::ui
{
namespace
{
const juce::String kFavs = "favourites", kPicks = "majonez's picks";
}

TableBrowser::TableBrowser (UiHost& h, int w) : host (h), which (w)
{
    setWantsKeyboardFocus (true);
    search.setFont (sans (12.f, 500));
    search.setColour (juce::TextEditor::backgroundColourId, C::field);
    search.setColour (juce::TextEditor::textColourId, C::cream);
    search.setColour (juce::TextEditor::outlineColourId, withA (C::sub, 0.25f));
    search.setColour (juce::TextEditor::focusedOutlineColourId, withA (C::gold, 0.6f));
    search.setTextToShowWhenEmpty ("search", C::quiet);
    search.onTextChange = [this] { refill(); };
    search.onEscapeKey = [this] { if (search.isEmpty()) { if (onClose) onClose(); } else search.clear(); refill(); };
    search.onReturnKey = [this] { grabKeyboardFocus(); };
    addAndMakeVisible (search);
    picksP.reset (new Pill (h, "picks first", [this] { picksOnly = ! picksOnly; picksP->setOn (picksOnly); refill(); }));
    picksP->setHelp ("only majonez's picks in each category: the tables that suit a swarm best (the most variety, smooth, neither dull nor harsh)");
    fileP.reset (new Pill (h, juce::String (juce::CharPointer_UTF8 ("a file\xe2\x80\xa6")), [this] { if (onFile) onFile(); }));
    fileP->setHelp ("load any wavetable, single cycle or sound from a file");
    folderP.reset (new Pill (h, juce::String (juce::CharPointer_UTF8 ("folder\xe2\x80\xa6")), [this] { folderMenu(); }));
    folderP->setHelp ("where your tables are: majonez lists every table in that folder and the folders inside it");
    closeP.reset (new Pill (h, "close", [this] { if (onClose) onClose(); }));
    closeP->setHelp ("close the browser (esc). the table you chose stays");
    for (auto* p : { picksP.get(), fileP.get(), folderP.get(), closeP.get() }) addAndMakeVisible (p);
    juce::SharedResourcePointer<UserSettings> s;
    favs = s->tableFavourites();
    rescan();
    // start where the table in use is
    auto& pr = host.proc();
    const int t = (int) pr.value (MajonezProcessor::tableParam (which));
    const auto& path = pr.userTablePaths[(size_t) which];
    juce::String want = t < Wavetables::userIndex() ? "b:" + juce::String (t) : pr.libraryChoice[(size_t) which];
    if (t == Wavetables::userIndex() && path.isNotEmpty() && ! path.startsWith ("majonez:")) want = "f:" + path;
    if (const auto* e = pr.library.find (want))
    {
        setCategory (cats.indexOf (e->category));
        for (int i = 0; i < (int) rows.size(); ++i) if (rows[(size_t) i] == e) sel = i;
        scrollToSel();
    }
    startTimerHz (10);
}

TableBrowser::~TableBrowser()
{
    alive->store (false);
    picPool.removeAllJobs (true, 3000);
}

void TableBrowser::rescan()
{
    auto& pr = host.proc();
    juce::SharedResourcePointer<UserSettings> s;
    const juce::File dir = s->libraryFolder().isNotEmpty() ? juce::File (s->libraryFolder()) : TableLibrary::defaultFolder();
    if (! dir.exists() && dir == TableLibrary::defaultFolder()) dir.createDirectory();
    if (pr.library.folder != dir || pr.library.entries().empty()) pr.library.scan (dir);
    cats.clear();
    cats.add (TableLibrary::ownCategory());
    if (! favs.isEmpty()) cats.add (kFavs);
    bool anyPick = false;
    for (const auto& e : pr.library.entries()) anyPick = anyPick || e.pick;
    if (anyPick) cats.add (kPicks);
    for (const auto& c : pr.library.categoriesInUse()) if (! cats.contains (c)) cats.add (c);
    const auto& lib = pr.library;
    if (lib.filesFound == 0)
        status = "no tables in " + dir.getFullPathName() + " yet: put your wavetable folders there (the Echo Sound Works ones, or any), or choose another folder";
    else
        status = juce::String (lib.filesFound) + " tables in " + dir.getFullPathName()
               + (lib.knownFound > 0 ? juce::String (", ") + juce::String (lib.knownFound - lib.copiesFound) + " of them sorted by majonez" : juce::String())
               + (lib.copiesFound > 0 ? " (" + juce::String (lib.copiesFound) + " copies left out)" : juce::String());
    setCategory (juce::jlimit (0, cats.size() - 1, cat));
}

int TableBrowser::countIn (const juce::String& c) const
{
    int n = 0;
    for (const auto& e : host.proc().library.entries())
        if (c == kFavs ? isFav (e) : (c == kPicks ? e.pick : e.category == c)) ++n;
    return n;
}

void TableBrowser::setCategory (int c)
{
    if (c < 0 || c >= cats.size()) return;
    cat = c;
    if (catR.getHeight() > 0)
    {
        const float top = (float) (c * kCatH), h = (float) catR.getHeight();
        if (top < catScroll) catScroll = top;
        if (top + (float) kCatH > catScroll + h) catScroll = top + (float) kCatH - h;
    }
    if (search.getText().isNotEmpty()) search.setText ({}, juce::dontSendNotification);
    refill();
    sel = -1;
    scroll = 0.f;
}

void TableBrowser::refill()
{
    const LibEntry* was = sel >= 0 && sel < (int) rows.size() ? rows[(size_t) sel] : nullptr;
    rows.clear();
    const auto q = search.getText().trim().toLowerCase();
    const auto& all = host.proc().library.entries();
    const auto c = cats[cat];
    for (const auto& e : all)
    {
        bool in;
        if (q.isNotEmpty()) in = e.name.toLowerCase().contains (q) || e.category.toLowerCase().contains (q);
        else in = c == kFavs ? isFav (e) : (c == kPicks ? e.pick : e.category == c);
        if (in && picksOnly && q.isEmpty() && c != TableLibrary::ownCategory() && c != kFavs && ! e.pick) in = false;
        if (in) rows.push_back (&e);
    }
    sel = -1;
    for (int i = 0; i < (int) rows.size(); ++i) if (rows[(size_t) i] == was) sel = i;
    scroll = juce::jlimit (0.f, std::max (0.f, (float) ((int) rows.size() * kRowH - listR.getHeight())), scroll);
    repaint();
}

juce::String TableBrowser::favKey (const LibEntry& e) const
{
    if (e.factory >= 0 || e.merged >= 0) return e.id;
    return "n:" + e.file.getFileNameWithoutExtension().trim().toLowerCase();
}

void TableBrowser::toggleFav (const LibEntry& e)
{
    const auto k = favKey (e);
    if (favs.contains (k)) favs.removeString (k); else favs.add (k);
    juce::SharedResourcePointer<UserSettings> s;
    s->setTableFavourites (favs);
    const auto now = cats[cat];
    const bool had = cats.contains (kFavs);
    if (had != ! favs.isEmpty())
    {
        if (had) cats.removeString (kFavs); else cats.insert (1, kFavs);
        cat = juce::jmax (0, cats.indexOf (now));
    }
    if (cats[cat] == kFavs) refill();
    host.showHelp (favs.contains (k) ? e.name + " is a favourite" : e.name + " is no longer a favourite");
    repaint();
}

void TableBrowser::choose (int row)
{
    if (row < 0 || row >= (int) rows.size()) return;
    sel = row;
    scrollToSel();
    const auto* e = rows[(size_t) row];
    loadingId = e->id;
    juce::Component::SafePointer<TableBrowser> safe (this);
    const auto name = e->name;
    host.proc().chooseLibraryTable (*e, [safe, name] (bool ok, const juce::String& err) {
        if (safe == nullptr) return;
        safe->loadingId.clear();
        safe->host.showHelp (ok ? (safe->which == 1 ? "second table: " : "table: ") + name : err);
        safe->repaint();
    }, which);
    repaint();
}

void TableBrowser::scrollToSel()
{
    if (sel < 0 || listR.getHeight() <= 0) return;
    const float top = (float) (sel * kRowH), bottom = top + (float) kRowH;
    if (top < scroll) scroll = top;
    if (bottom > scroll + (float) listR.getHeight()) scroll = bottom - (float) listR.getHeight();
}

void TableBrowser::resized()
{
    const int W = getWidth(), H = getHeight();
    search.setBounds (96, 12, 200, 24);
    picksP->setBounds (304, 13, picksP->idealWidth(), 22);
    closeP->setBounds (W - 16 - closeP->idealWidth(), 13, closeP->idealWidth(), 22);
    folderP->setBounds (closeP->getX() - 6 - folderP->idealWidth(), 13, folderP->idealWidth(), 22);
    fileP->setBounds (folderP->getX() - 6 - fileP->idealWidth(), 13, fileP->idealWidth(), 22);
    catR = { 14, 48, 176, H - 48 - 34 };
    listR = { 198, 48, 330, H - 48 - 34 };
    infoR = { 538, 48, W - 538 - 14, H - 48 - 34 };
    // (opened on the table in use: its category and row in view)
    catScroll = juce::jlimit (0.f, std::max (0.f, (float) (cats.size() * kCatH - catR.getHeight())), catScroll);
    if ((float) (cat * kCatH) + (float) kCatH > catScroll + (float) catR.getHeight()) catScroll = (float) ((cat + 1) * kCatH - catR.getHeight());
    scrollToSel();
}

int TableBrowser::rowAt (juce::Point<int> p) const
{
    if (! listR.contains (p)) return -1;
    const int i = (int) ((float) (p.y - listR.getY()) + scroll) / kRowH;
    return i >= 0 && i < (int) rows.size() ? i : -1;
}

int TableBrowser::catAt (juce::Point<int> p) const
{
    if (! catR.contains (p)) return -1;
    const int i = (int) ((float) (p.y - catR.getY()) + catScroll) / kCatH;
    return i >= 0 && i < cats.size() ? i : -1;
}

void TableBrowser::drawPicture (juce::Graphics& g, const LibEntry& e, juce::Rectangle<float> r, juce::Colour c, bool big)
{
    auto it = pics.find (e.id);
    if (it == pics.end())
    {
        if (asked.insert (e.id).second)
        {
            const LibEntry copy = e;
            auto token = alive;
            juce::Component::SafePointer<TableBrowser> safe (this);
            picPool.addJob ([copy, token, safe] {
                if (! token->load()) return;
                auto pic = TableLibrary::picture (copy, 6, 64);
                juce::MessageManager::callAsync ([copy, pic, safe] { if (safe != nullptr) { safe->pics[copy.id] = pic; safe->repaint(); } });
            });
        }
        return;
    }
    const auto& fr = it->second;
    const int n = (int) fr.size();
    for (int k = 0; k < n; ++k)
    {
        // the frames from the back (the first, faint) to the front (the last); in the big picture each a little higher
        const float lift = big ? (float) k / std::max (1, n - 1) * r.getHeight() * 0.35f : 0.f;
        const float h = big ? r.getHeight() * 0.32f : r.getHeight() * 0.45f;
        const float cy = big ? r.getBottom() - h - lift : r.getCentreY();
        const float dx = big ? (float) k * 3.f : 0.f;
        juce::Path p;
        const auto& pts = fr[(size_t) k];
        for (size_t i = 0; i < pts.size(); ++i)
        {
            const float x = r.getX() + dx + (float) i / (float) (pts.size() - 1) * (r.getWidth() - (big ? 18.f : 0.f));
            const float y = cy - pts[i] * h;
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        g.setColour (withA (c, 0.25f + 0.75f * (float) (k + 1) / (float) n));
        g.strokePath (p, juce::PathStrokeType (big ? 1.3f : 1.f));
    }
}

void TableBrowser::paint (juce::Graphics& g)
{
    auto& pr = host.proc();
    const auto r = getLocalBounds().toFloat();
    g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillRoundedRectangle (r.reduced (2.f).translated (0.f, 5.f), 14.f);
    g.setColour (C::card); g.fillRoundedRectangle (r.reduced (2.f), 12.f);
    g.setColour (withA (C::sub, 0.18f)); g.drawRoundedRectangle (r.reduced (2.5f), 12.f, 1.f);
    g.setFont (sans (13.f, 600)); g.setColour (C::cream);
    g.drawText (which == 1 ? "2nd table" : "tables", juce::Rectangle<float> (20.f, 12.f, 74.f, 24.f), juce::Justification::centredLeft, false);
    const auto timbre = sectionHue (STimbre);

    // the categories
    const bool searching = search.getText().isNotEmpty();
    {
    juce::Graphics::ScopedSaveState catClip (g);
    g.reduceClipRegion (catR);
    for (int i = 0; i < cats.size(); ++i)
    {
        const juce::Rectangle<float> cr ((float) catR.getX(), (float) (catR.getY() + i * kCatH) - catScroll, (float) catR.getWidth(), (float) kCatH - 2.f);
        if (cr.getY() > (float) catR.getBottom()) break;
        const bool on = i == cat && ! searching;
        if (on) { g.setColour (withA (timbre, 0.16f)); g.fillRoundedRectangle (cr, 6.f); }
        else if (i == hoverCat) { g.setColour (withA (C::sub, 0.06f)); g.fillRoundedRectangle (cr, 6.f); }
        const auto& c = cats[i];
        g.setFont (sans (11.5f, on ? 600 : 400));
        g.setColour (on ? C::cream : (c == TableLibrary::ownCategory() || c == kFavs || c == kPicks ? C::body : C::sub));
        g.drawText (c, cr.reduced (8.f, 0.f), juce::Justification::centredLeft, true);
        g.setFont (mono (9.5f, 400)); g.setColour (C::quiet);
        g.drawText (juce::String (countIn (c)), cr.reduced (8.f, 0.f), juce::Justification::centredRight, false);
        if (i == 0 || c == kPicks) { g.setColour (withA (C::sub, 0.12f)); g.fillRect (cr.getX() + 6.f, cr.getBottom() + 0.5f, cr.getWidth() - 12.f, 1.f); }
    }
    }

    // the tables
    {
        juce::Graphics::ScopedSaveState st (g);
        g.reduceClipRegion (listR);
        g.setColour (withA (C::field, 0.6f)); g.fillRoundedRectangle (listR.toFloat(), 8.f);
        const int first = std::max (0, (int) (scroll / (float) kRowH));
        for (int i = first; i < (int) rows.size(); ++i)
        {
            const float y = (float) listR.getY() + (float) (i * kRowH) - scroll;
            if (y > (float) listR.getBottom()) break;
            const auto& e = *rows[(size_t) i];
            const juce::Rectangle<float> rr ((float) listR.getX() + 3.f, y + 1.f, (float) listR.getWidth() - 6.f, (float) kRowH - 2.f);
            const bool chosen = i == sel;
            if (chosen) { g.setColour (withA (timbre, 0.18f)); g.fillRoundedRectangle (rr, 6.f); }
            else if (i == hoverRow) { g.setColour (withA (C::sub, 0.06f)); g.fillRoundedRectangle (rr, 6.f); }
            drawPicture (g, e, { rr.getX() + 6.f, rr.getY() + 3.f, 58.f, rr.getHeight() - 6.f }, chosen ? timbre : C::sub, false);
            g.setFont (sans (11.5f, chosen ? 600 : 400)); g.setColour (chosen ? C::cream : C::body);
            float nx = rr.getX() + 74.f;
            g.drawText (e.name, juce::Rectangle<float> (nx, rr.getY(), rr.getWidth() - 74.f - (searching ? 150.f : 44.f), rr.getHeight()), juce::Justification::centredLeft, true);
            if (searching)
            {
                g.setFont (sans (9.5f, 400)); g.setColour (C::quiet);
                g.drawText (e.category, juce::Rectangle<float> (rr.getRight() - 150.f, rr.getY(), 106.f, rr.getHeight()), juce::Justification::centredRight, true);
            }
            if (e.pick) { g.setColour (C::gold); g.fillEllipse (rr.getRight() - 36.f, rr.getCentreY() - 2.5f, 5.f, 5.f); }
            // the star
            const bool fav = isFav (e);
            g.setFont (sans (13.f, 400));
            g.setColour (fav ? C::amber : withA (C::quiet, i == hoverRow || chosen ? 0.7f : 0.25f));
            g.drawText (juce::String (juce::CharPointer_UTF8 (fav ? "\xe2\x98\x85" : "\xe2\x98\x86")), juce::Rectangle<float> (rr.getRight() - 24.f, rr.getY(), 20.f, rr.getHeight()), juce::Justification::centred, false);
            if (e.id == loadingId) { g.setColour (withA (C::gold, 0.5f + 0.5f * std::sin ((float) host.now() * 8.f))); g.fillRect (rr.getX() + 6.f, rr.getBottom() - 2.f, 58.f, 1.5f); }
        }
        if (rows.empty())
        {
            g.setFont (sans (11.f, 400)); g.setColour (C::quiet);
            g.drawFittedText (searching ? juce::String ("nothing called that") : cats[cat] == kFavs ? juce::String ("no favourites yet: the star on a table keeps it here")
                                                                               : juce::String ("no tables here"), listR.reduced (16), juce::Justification::centred, 3);
        }
    }
    // the scroll bar
    if ((int) rows.size() * kRowH > listR.getHeight())
    {
        const float total = (float) ((int) rows.size() * kRowH), h = (float) listR.getHeight();
        g.setColour (withA (C::sub, 0.25f));
        g.fillRoundedRectangle ((float) listR.getRight() - 4.f, (float) listR.getY() + scroll / total * h, 3.f, std::max (16.f, h * h / total), 1.5f);
    }

    // the one chosen
    if (sel >= 0 && sel < (int) rows.size())
    {
        const auto& e = *rows[(size_t) sel];
        auto ir = infoR.toFloat();
        g.setColour (withA (C::field, 0.6f)); g.fillRoundedRectangle (ir, 8.f);
        drawPicture (g, e, ir.withHeight (130.f).reduced (12.f, 14.f), timbre, true);
        float y = ir.getY() + 140.f;
        g.setFont (sans (13.f, 600)); g.setColour (C::cream);
        g.drawFittedText (e.name, juce::Rectangle<int> ((int) ir.getX() + 12, (int) y, (int) ir.getWidth() - 24, 36), juce::Justification::topLeft, 2);
        y += 38.f;
        g.setFont (sans (10.5f, 400)); g.setColour (C::sub);
        juce::StringArray lines;
        lines.add (e.category + (e.pick ? juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 a pick")) : juce::String()));
        const bool inUse = (int) pr.value (MajonezProcessor::tableParam (which)) == (e.factory >= 0 ? e.factory : Wavetables::userIndex()) && (e.factory >= 0 || pr.libraryChoice[(size_t) which] == e.id) && loadingId.isEmpty();
        if (inUse) lines.add (juce::String (pr.tableNow (which).frames()) + " frames, in use");
        else if (loadingId == e.id) lines.add (juce::String (juce::CharPointer_UTF8 ("loading\xe2\x80\xa6")));
        if (e.merged >= 0) lines.add ("one cycle from each of " + juce::String ((int) e.members.size()) + " old synths, morphed: position picks a synth");
        else if (e.file != juce::File()) lines.add (e.file.getFileName());
        for (const auto& l : lines)
        {
            g.drawFittedText (l, juce::Rectangle<int> ((int) ir.getX() + 12, (int) y, (int) ir.getWidth() - 24, 30), juce::Justification::topLeft, 2);
            y += l.length() > 28 ? 30.f : 16.f;
        }
        g.setFont (sans (9.5f, 400)); g.setColour (C::quiet);
        g.drawFittedText (juce::String (juce::CharPointer_UTF8 ("\xe2\x86\x91 \xe2\x86\x93 the next table  \xc2\xb7  \xe2\x86\x90 \xe2\x86\x92 the next category  \xc2\xb7  enter or esc: done")),
                          juce::Rectangle<int> ((int) ir.getX() + 12, (int) ir.getBottom() - 40, (int) ir.getWidth() - 24, 32), juce::Justification::bottomLeft, 3);
    }
    else
    {
        g.setFont (sans (10.5f, 400)); g.setColour (C::quiet);
        g.drawFittedText ("choose a table: it plays at once. the gold dot marks majonez's picks; the star keeps one in your favourites",
                          infoR.reduced (12), juce::Justification::topLeft, 6);
    }
    // where they are
    g.setFont (sans (10.f, 400)); g.setColour (C::quiet);
    g.drawText (status, juce::Rectangle<float> (20.f, (float) getHeight() - 30.f, (float) getWidth() - 40.f, 22.f), juce::Justification::centredLeft, true);
}

void TableBrowser::mouseMove (const juce::MouseEvent& e)
{
    const int r = rowAt (e.getPosition()), c = catAt (e.getPosition());
    if (r != hoverRow || c != hoverCat) { hoverRow = r; hoverCat = c; repaint(); }
}

void TableBrowser::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    if (const int c = catAt (e.getPosition()); c >= 0) { setCategory (c); return; }
    if (const int r = rowAt (e.getPosition()); r >= 0)
    {
        if (e.x > listR.getRight() - 28) { toggleFav (*rows[(size_t) r]); return; }
        choose (r);
    }
}

void TableBrowser::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (rowAt (e.getPosition()) >= 0 && e.x <= listR.getRight() - 28 && onClose) onClose();
}

void TableBrowser::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (catR.contains (e.getPosition()))
    {
        const float maxC = std::max (0.f, (float) (cats.size() * kCatH - catR.getHeight()));
        catScroll = juce::jlimit (0.f, maxC, catScroll - w.deltaY * 160.f);
        repaint();
        return;
    }
    if (! listR.contains (e.getPosition())) return;
    const float maxS = std::max (0.f, (float) ((int) rows.size() * kRowH - listR.getHeight()));
    scroll = juce::jlimit (0.f, maxS, scroll - w.deltaY * 240.f);
    repaint();
}

bool TableBrowser::keyPressed (const juce::KeyPress& k)
{
    const int code = k.getKeyCode();
    if (code == juce::KeyPress::upKey) { choose (sel < 0 ? 0 : std::max (0, sel - 1)); return true; }
    if (code == juce::KeyPress::downKey) { choose (sel < 0 ? 0 : std::min ((int) rows.size() - 1, sel + 1)); return true; }
    if (code == juce::KeyPress::leftKey) { setCategory (std::max (0, cat - 1)); return true; }
    if (code == juce::KeyPress::rightKey) { setCategory (std::min (cats.size() - 1, cat + 1)); return true; }
    if (code == juce::KeyPress::returnKey || code == juce::KeyPress::escapeKey) { if (onClose) onClose(); return true; }
    const auto ch = k.getTextCharacter();
    if (ch >= ' ' && ! k.getModifiers().isCommandDown())
    {
        // typing: a search
        search.grabKeyboardFocus();
        search.insertTextAtCaret (juce::String::charToString (ch));
        return true;
    }
    return false;
}

void TableBrowser::folderMenu()
{
    juce::SharedResourcePointer<UserSettings> s;
    const auto dir = host.proc().library.folder;
    juce::PopupMenu m;
    m.addSectionHeader (dir.getFullPathName());
    m.addItem (1, juce::String (juce::CharPointer_UTF8 ("choose another folder\xe2\x80\xa6")));
    m.addItem (2, "show it");
    m.addItem (3, "look again (new tables)");
    if (s->libraryFolder().isNotEmpty()) m.addItem (4, "back to Documents/majonez/Tables");
    juce::Component::SafePointer<TableBrowser> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (folderP.get()), [safe, dir] (int r) {
        if (safe == nullptr || r == 0) return;
        juce::SharedResourcePointer<UserSettings> st;
        if (r == 2) { dir.startAsProcess(); return; }
        if (r == 3) { safe->host.proc().library.scan (dir); safe->rescan(); return; }
        if (r == 4) { st->setLibraryFolder ({}); safe->rescan(); return; }
        safe->chooser = std::make_unique<juce::FileChooser> ("the folder your wavetables are in", dir.exists() ? dir : TableLibrary::defaultFolder());
        safe->chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safe] (const juce::FileChooser& fc) {
            if (safe == nullptr) return;
            const auto f = fc.getResult();
            if (! f.isDirectory()) return;
            juce::SharedResourcePointer<UserSettings> st2;
            st2->setLibraryFolder (f.getFullPathName());
            safe->rescan();
        });
    });
}
} // namespace mz::ui
