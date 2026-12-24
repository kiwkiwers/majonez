// majonez: the table browser. Categories on the left (majonez's own, your favourites, the picks, then what the tables
// sound like), the tables in the middle with a small picture of each, the one chosen on the right. Choosing one loads
// it at once, so you hear it as you go: up and down for the next, left and right for the next category.
#pragma once
#include "Widgets.h"
#include "../TableLibrary.h"
#include <set>
#include <map>

namespace mz::ui
{
class TableBrowser : public juce::Component, private juce::Timer
{
public:
    explicit TableBrowser (UiHost& h, int which = 0);          // which: 0 the table, 1 the second one
    int whichTable() const noexcept { return which; }
    ~TableBrowser() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    std::function<void()> onClose, onFile;
    // (tests)
    void selectCategoryForTests (const juce::String& c) { setCategory (cats.indexOf (c)); }
    int rowCountForTests() const noexcept { return (int) rows.size(); }
    void chooseRowForTests (int i) { choose (i); }
    void searchForTests (const juce::String& s) { search.setText (s, juce::dontSendNotification); refill(); }
    void picturesNowForTests() { for (const auto* e : rows) if (pics.count (e->id) == 0) { pics[e->id] = TableLibrary::picture (*e, 6, 64); asked.insert (e->id); } repaint(); }
private:
    UiHost& host;
    const int which;
    juce::TextEditor search;
    std::unique_ptr<Pill> picksP, fileP, folderP, closeP;
    juce::StringArray cats;
    int cat = 0, sel = -1, hoverRow = -1, hoverCat = -1;
    bool picksOnly = false;
    float scroll = 0.f, catScroll = 0.f;
    std::vector<const LibEntry*> rows;
    juce::StringArray favs;
    juce::String status, loadingId;
    std::map<juce::String, std::vector<std::vector<float>>> pics;
    std::set<juce::String> asked;
    juce::ThreadPool picPool { 1 };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    juce::Rectangle<int> catR, listR, infoR;
    std::unique_ptr<juce::FileChooser> chooser;
    static constexpr int kRowH = 30, kCatH = 20;

    void rescan();
    void setCategory (int c);
    void refill();
    void choose (int row);
    void scrollToSel();
    int rowAt (juce::Point<int> p) const;
    int catAt (juce::Point<int> p) const;
    juce::String favKey (const LibEntry& e) const;
    bool isFav (const LibEntry& e) const { return favs.contains (favKey (e)); }
    void toggleFav (const LibEntry& e);
    void drawPicture (juce::Graphics&, const LibEntry& e, juce::Rectangle<float> r, juce::Colour c, bool big);
    void folderMenu();
    int countIn (const juce::String& c) const;
    void timerCallback() override { repaint(); }
};
} // namespace mz::ui
