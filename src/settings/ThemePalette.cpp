#include "ThemePalette.h"

#include <QHash>
#include <QStringList>

QVariantMap ThemePalette::build(bool dark, const QColor &accent, bool retro)
{
    const QStringList keys={QStringLiteral("#111216"),QStringLiteral("#17181d"),QStringLiteral("#191a20"),QStringLiteral("#1b1c22"),QStringLiteral("#1e1f25"),QStringLiteral("#1e332b"),QStringLiteral("#1f352c"),QStringLiteral("#201a20"),QStringLiteral("#202127"),QStringLiteral("#22232a"),QStringLiteral("#23242a"),QStringLiteral("#24252c"),QStringLiteral("#282930"),QStringLiteral("#282932"),QStringLiteral("#29232d"),QStringLiteral("#292a31"),QStringLiteral("#292a32"),QStringLiteral("#2a2229"),QStringLiteral("#2a2630"),QStringLiteral("#2b2c34"),QStringLiteral("#2c2d34"),QStringLiteral("#2d2e37"),QStringLiteral("#2e252d"),QStringLiteral("#30212a"),QStringLiteral("#30222a"),QStringLiteral("#30313a"),QStringLiteral("#315542"),QStringLiteral("#34353e"),QStringLiteral("#37313a"),QStringLiteral("#382830"),QStringLiteral("#383942"),QStringLiteral("#39222b"),QStringLiteral("#3b2229"),QStringLiteral("#4a2c37"),QStringLiteral("#50303a"),QStringLiteral("#555660"),QStringLiteral("#56303d"),QStringLiteral("#60616c"),QStringLiteral("#6a3645"),QStringLiteral("#6b3642"),QStringLiteral("#71727d"),QStringLiteral("#747580"),QStringLiteral("#74d3aa"),QStringLiteral("#75404e"),QStringLiteral("#777984"),QStringLiteral("#7b7c87"),QStringLiteral("#858692"),QStringLiteral("#888994"),QStringLiteral("#898a95"),QStringLiteral("#8b8c97"),QStringLiteral("#8e4359"),QStringLiteral("#8f909b"),QStringLiteral("#90919c"),QStringLiteral("#9697a3"),QStringLiteral("#999aa4"),QStringLiteral("#9b9ca7"),QStringLiteral("#a0a1ac"),QStringLiteral("#a1a2ac"),QStringLiteral("#a5a5ae"),QStringLiteral("#a5a6b0"),QStringLiteral("#aa111216"),QStringLiteral("#aa191a20"),QStringLiteral("#aa9da3"),QStringLiteral("#aaa0a7"),QStringLiteral("#aaaab4"),QStringLiteral("#aeb0ba"),QStringLiteral("#b0b1bb"),QStringLiteral("#b5b6c0"),QStringLiteral("#bd8b99"),QStringLiteral("#c3c2ca"),QStringLiteral("#c8c7cf"),QStringLiteral("#d45270"),QStringLiteral("#d7d6dc"),QStringLiteral("#de8197"),QStringLiteral("#dedde3"),QStringLiteral("#e5e4e8"),QStringLiteral("#e7a0b1"),QStringLiteral("#e7b879"),QStringLiteral("#e88ba0"),QStringLiteral("#e96782"),QStringLiteral("#eaa0b2"),QStringLiteral("#eeedf0"),QStringLiteral("#efedf1"),QStringLiteral("#f08a9b"),QStringLiteral("#f0eef2"),QStringLiteral("#f1be79"),QStringLiteral("#f1c1c8"),QStringLiteral("#f1eff2"),QStringLiteral("#f2f1f4"),QStringLiteral("#f3c6d0"),QStringLiteral("#f3f1f4"),QStringLiteral("#f6f1f3"),QStringLiteral("#ff4f68"),QStringLiteral("#ff8d9c"),QStringLiteral("#ffb8c7"),QStringLiteral("#ffd166"),QStringLiteral("#fff0f3"),QStringLiteral("#fff2f4"),QStringLiteral("#fff3f6")};
    QVariantMap result;
    const auto blend=[](QColor a,QColor b,double ratio){return QColor::fromRgbF(a.redF()*ratio+b.redF()*(1-ratio),a.greenF()*ratio+b.greenF()*(1-ratio),a.blueF()*ratio+b.blueF()*(1-ratio));};
    for(const auto &key:keys) {
        QColor color(key);
        if(key==QStringLiteral("#e96782"))color=accent;
        else if(QStringList{QStringLiteral("#39222b"),QStringLiteral("#30222a"),QStringLiteral("#2a2229"),QStringLiteral("#4a2c37"),QStringLiteral("#2e252d")}.contains(key))color=blend(accent,dark?QColor(QStringLiteral("#111216")):QColor(Qt::white),dark?0.24:0.12);
        else if(QStringList{QStringLiteral("#e7a0b1"),QStringLiteral("#eaa0b2"),QStringLiteral("#e88ba0"),QStringLiteral("#de8197"),QStringLiteral("#d45270")}.contains(key))color=dark?accent.lighter(120):accent.darker(135);
        else if(!dark && color.alpha()==255) {
            if(color.saturationF()<0.24) {
                if(color.valueF()<0.17)color=QColor(QStringLiteral("#f2f3f7"));
                else if(color.valueF()<0.25)color=QColor(QStringLiteral("#ffffff"));
                else if(color.valueF()<0.42)color=QColor(QStringLiteral("#c8ccd6"));
                else if(color.valueF()<0.73)color=QColor(QStringLiteral("#626777"));
                else color=QColor(QStringLiteral("#20232b"));
            } else if(color.valueF()<0.45)color=blend(color,QColor(Qt::white),0.15);
            else color=color.darker(175);
        }
        result.insert(key,color);
    }

    if (retro) {
        const QColor window(QStringLiteral("#030A19"));
        const QColor panel(QStringLiteral("#071329"));
        const QColor raised(QStringLiteral("#0B1C36"));
        const QColor inset(QStringLiteral("#020916"));
        const QColor hover(QStringLiteral("#10244F"));
        const QColor border(QStringLiteral("#294A78"));
        const QColor borderStrong(QStringLiteral("#5278B2"));
        const QColor muted(QStringLiteral("#9EBCEB"));
        const QColor disabled(QStringLiteral("#6F86A9"));
        const QColor primary(QStringLiteral("#EAF2FF"));
        const QColor cyan(QStringLiteral("#00D9FF"));
        const QColor cyanLight(QStringLiteral("#70E9FF"));
        const QColor blue(QStringLiteral("#0752E6"));
        const QColor green(QStringLiteral("#28EAA0"));
        const QColor warning(QStringLiteral("#FFD44A"));
        const QColor error(QStringLiteral("#FF537D"));
        const QColor errorSurface(QStringLiteral("#301725"));
        const QColor successSurface(QStringLiteral("#082C29"));
        QHash<QString, QColor> overrides;
        const auto assign = [&overrides](const QStringList &names, const QColor &color) {
            for (const QString &name : names) overrides.insert(name, color);
        };
        assign({QStringLiteral("#111216")}, window);
        assign({QStringLiteral("#17181d"),QStringLiteral("#191a20"),QStringLiteral("#1b1c22"),QStringLiteral("#1e1f25"),QStringLiteral("#23242a"),QStringLiteral("#24252c"),QStringLiteral("#282930"),QStringLiteral("#282932")}, panel);
        assign({QStringLiteral("#202127"),QStringLiteral("#2a2630"),QStringLiteral("#2b2c34"),QStringLiteral("#2c2d34")}, raised);
        assign({QStringLiteral("#22232a"),QStringLiteral("#292a31"),QStringLiteral("#292a32")}, hover);
        assign({QStringLiteral("#2d2e37"),QStringLiteral("#34353e"),QStringLiteral("#383942")}, border);
        assign({QStringLiteral("#30313a"),QStringLiteral("#37313a"),QStringLiteral("#29232d")}, borderStrong);
        assign({QStringLiteral("#39222b"),QStringLiteral("#30222a"),QStringLiteral("#30212a"),QStringLiteral("#2a2229"),QStringLiteral("#382830")}, blue);
        assign({QStringLiteral("#1e332b"),QStringLiteral("#1f352c"),QStringLiteral("#315542")}, successSurface);
        assign({QStringLiteral("#201a20"),QStringLiteral("#3b2229"),QStringLiteral("#4a2c37"),QStringLiteral("#50303a"),QStringLiteral("#56303d")}, errorSurface);
        assign({QStringLiteral("#6a3645"),QStringLiteral("#6b3642"),QStringLiteral("#75404e")}, QColor(QStringLiteral("#77334B")));
        assign({QStringLiteral("#e96782"),QStringLiteral("#e7a0b1"),QStringLiteral("#eaa0b2"),QStringLiteral("#e88ba0"),QStringLiteral("#de8197"),QStringLiteral("#d45270"),QStringLiteral("#bd8b99"),QStringLiteral("#8e4359")}, cyan);
        assign({QStringLiteral("#f1c1c8"),QStringLiteral("#f3c6d0"),QStringLiteral("#f6f1f3"),QStringLiteral("#ffb8c7")}, cyanLight);
        assign({QStringLiteral("#74d3aa")}, green);
        assign({QStringLiteral("#e7b879"),QStringLiteral("#f1be79"),QStringLiteral("#ffd166")}, warning);
        assign({QStringLiteral("#ff8d9c"),QStringLiteral("#f08a9b"),QStringLiteral("#ff4f68")}, error);
        assign({QStringLiteral("#60616c")}, disabled);
        assign({QStringLiteral("#71727d"),QStringLiteral("#747580"),QStringLiteral("#777984"),QStringLiteral("#7b7c87"),QStringLiteral("#858692"),QStringLiteral("#888994"),QStringLiteral("#898a95"),QStringLiteral("#8b8c97"),QStringLiteral("#8f909b"),QStringLiteral("#90919c"),QStringLiteral("#9697a3"),QStringLiteral("#999aa4"),QStringLiteral("#9b9ca7"),QStringLiteral("#a0a1ac"),QStringLiteral("#a1a2ac"),QStringLiteral("#a5a5ae"),QStringLiteral("#a5a6b0"),QStringLiteral("#aa9da3"),QStringLiteral("#aaa0a7"),QStringLiteral("#aaaab4"),QStringLiteral("#aeb0ba"),QStringLiteral("#b0b1bb"),QStringLiteral("#b5b6c0")}, muted);
        assign({QStringLiteral("#555660")}, disabled);
        assign({QStringLiteral("#c3c2ca"),QStringLiteral("#c8c7cf"),QStringLiteral("#d7d6dc"),QStringLiteral("#dedde3"),QStringLiteral("#e5e4e8"),QStringLiteral("#eeedf0"),QStringLiteral("#efedf1"),QStringLiteral("#f0eef2"),QStringLiteral("#f1eff2"),QStringLiteral("#f2f1f4"),QStringLiteral("#f3f1f4"),QStringLiteral("#fff0f3"),QStringLiteral("#fff2f4"),QStringLiteral("#fff3f6")}, primary);
        for (auto it = result.begin(); it != result.end(); ++it) {
            const QString key = it.key().toLower();
            QColor color = overrides.value(key, it.value().value<QColor>());
            if (!overrides.contains(key)) {
                const QColor source(key);
                const qreal luminance = 0.2126 * source.redF() + 0.7152 * source.greenF() + 0.0722 * source.blueF();
                if (luminance < 0.055) color = inset;
                else if (luminance < 0.12) color = panel;
                else if (luminance < 0.22) color = raised;
                else if (luminance < 0.38) color = border;
                else if (luminance < 0.58) color = disabled;
                else if (luminance < 0.78) color = muted;
                else color = primary;
            }
            const QColor source(key);
            if (source.alpha() < 255) color.setAlpha(source.alpha());
            it.value() = color;
        }
        result.insert(QStringLiteral("window"), window);
        result.insert(QStringLiteral("sidebar"), panel);
        result.insert(QStringLiteral("surface"), panel);
        result.insert(QStringLiteral("raisedSurface"), raised);
        result.insert(QStringLiteral("insetSurface"), inset);
        result.insert(QStringLiteral("hover"), hover);
        result.insert(QStringLiteral("selection"), blue);
        result.insert(QStringLiteral("text"), primary);
        result.insert(QStringLiteral("secondaryText"), muted);
        result.insert(QStringLiteral("disabledText"), disabled);
        result.insert(QStringLiteral("border"), border);
        result.insert(QStringLiteral("borderStrong"), borderStrong);
        result.insert(QStringLiteral("sidebarBorder"), border);
        result.insert(QStringLiteral("separator"), border);
        result.insert(QStringLiteral("highlightBorder"), QColor(QStringLiteral("#7DADFF")));
        result.insert(QStringLiteral("shadowBorder"), QColor(QStringLiteral("#10244F")));
        result.insert(QStringLiteral("focus"), cyan);
        result.insert(QStringLiteral("accent"), cyan);
        result.insert(QStringLiteral("accentSoft"), blue);
        result.insert(QStringLiteral("success"), green);
        result.insert(QStringLiteral("warning"), warning);
        result.insert(QStringLiteral("error"), error);
        result.insert(QStringLiteral("destructive"), error);
        result.insert(QStringLiteral("controlHeight"), 36);
        result.insert(QStringLiteral("panelRadius"), 2);
        result.insert(QStringLiteral("borderWidth"), 1.0);
        result.insert(QStringLiteral("frameWidth"), 2.0);
        result.insert(QStringLiteral("spacingUnit"), 4);
        result.insert(QStringLiteral("fontFamily"), QStringLiteral("Cascadia Code"));
    } else {
        result.insert(QStringLiteral("window"), result.value(QStringLiteral("#111216")));
        result.insert(QStringLiteral("sidebar"), result.value(QStringLiteral("#17181d")));
        result.insert(QStringLiteral("surface"), result.value(QStringLiteral("#191a20")));
        result.insert(QStringLiteral("raisedSurface"), result.value(QStringLiteral("#202127")));
        result.insert(QStringLiteral("insetSurface"), result.value(QStringLiteral("#17181d")));
        result.insert(QStringLiteral("hover"), result.value(QStringLiteral("#292a32")));
        result.insert(QStringLiteral("selection"), result.value(QStringLiteral("#39222b")));
        result.insert(QStringLiteral("text"), result.value(QStringLiteral("#f2f1f4")));
        result.insert(QStringLiteral("secondaryText"), result.value(QStringLiteral("#9697a3")));
        result.insert(QStringLiteral("disabledText"), result.value(QStringLiteral("#71727d")));
        result.insert(QStringLiteral("border"), result.value(QStringLiteral("#2d2e37")));
        result.insert(QStringLiteral("borderStrong"), result.value(QStringLiteral("#383942")));
        result.insert(QStringLiteral("sidebarBorder"), result.value(QStringLiteral("#24252c")));
        result.insert(QStringLiteral("separator"), result.value(QStringLiteral("#292a31")));
        result.insert(QStringLiteral("highlightBorder"), result.value(QStringLiteral("#555660")));
        result.insert(QStringLiteral("shadowBorder"), result.value(QStringLiteral("#111216")));
        result.insert(QStringLiteral("focus"), result.value(QStringLiteral("#e96782")));
        result.insert(QStringLiteral("accent"), result.value(QStringLiteral("#e96782")));
        result.insert(QStringLiteral("accentSoft"), result.value(QStringLiteral("#39222b")));
        result.insert(QStringLiteral("success"), result.value(QStringLiteral("#74d3aa")));
        result.insert(QStringLiteral("warning"), result.value(QStringLiteral("#e7b879")));
        result.insert(QStringLiteral("error"), result.value(QStringLiteral("#ff8d9c")));
        result.insert(QStringLiteral("destructive"), result.value(QStringLiteral("#ff8d9c")));
        result.insert(QStringLiteral("controlHeight"), 40);
        result.insert(QStringLiteral("panelRadius"), 12);
        result.insert(QStringLiteral("borderWidth"), 1.0);
        result.insert(QStringLiteral("frameWidth"), 0.0);
        result.insert(QStringLiteral("spacingUnit"), 4);
        result.insert(QStringLiteral("fontFamily"), QString());
    }
    return result;

}
