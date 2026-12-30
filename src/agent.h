#pragma once

#include <QDateTime>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QRect>
#include <QSet>
#include <QUrl>
#include <QVector>
#include <functional>
#include <optional>

#include "apps.h"
#include "brain.h"
#include "hands.h"

// Runs one command: ask the model for a step, do it, show it what changed,
// repeat. Everything that sends, runs or deletes something stops here first
// for the user's yes.
class Agent : public QObject {
    Q_OBJECT

public:
    struct Exchange {
        QString command;
        QStringList added; // what the user said while it was going
        QStringList steps;
        QString answer; // empty while it is going
        bool fromPhone = false;
        qint64 began = 0;
        int seconds = 0;
    };
    struct Question {
        int id = 0;
        QString title, detail, yes;
        // The parts of a detail about a window: which one, what the model says it is for, and the text there.
        QString where, why, words;
    };

    Agent(Hands *hands, Brain *brain, QObject *parent = nullptr);

    bool busy() const { return m_busy; }
    // The answer so far, while it is still being written.
    const QString &saying() const { return m_saying; }
    const QVector<Exchange> &log() const { return m_log; }
    const std::optional<Question> &question() const { return m_question; }

    bool start(const QString &command, bool fromPhone = false);
    // More words for the command that is going, or a change of mind. False when there is none that takes them.
    bool add(const QString &words);
    void stop();
    void startFresh();
    // The next command starts a new conversation with the model, and is told in words what went before.
    void moveOn() { m_movedOn = true; }
    // False when that question has gone.
    bool answer(int id, bool yes);
    void ask(const QString &title, const QString &detail, const QString &yes, std::function<void(bool)> then) { ask(Question{0, title, detail, yes, {}, {}, {}}, std::move(then)); }
    void ask(Question question, std::function<void(bool)> then);
    // Drops a question someone answered elsewhere.
    void withdraw();
    void show(const QString &step);

    // Hands a command to the paired phone. Unset while there is none.
    std::function<void(const QString &, Done)> phone;
    // Changes something about the desktop itself, such as the volume. Unset where there is no real one.
    std::function<void(const QString &, const QString &, Done)> direct;
    // Reads a public web page without the browser. Unset in tests.
    std::function<void(const QUrl &, Done)> page;
    // Gets ready to read the pages a command names, while the model is still deciding. Unset in tests.
    std::function<void(const QString &)> warm;
    // Hands a folder or web address to the desktop. False if it couldn't. Unset, that is xdg-open.
    std::function<bool(const QString &)> opener;
    // Milliseconds an app gets to react before it is read again.
    int settle = 500;
    bool appsDescribe = true; // whether apps it opens are asked to list their controls

signals:
    void changed();
    void sayingChanged();
    void finished(const QString &answer, bool fromPhone);

private:
    struct Element {
        QString window, name, role;
        double x = 0, y = 0;
    };
    struct Picture {
        QString window;
        QRectF area;
        double scale = 1;
        QImage image;
        int turn = 0; // which turn it was taken in: the model has only seen those from before this one
    };

    // Wraps a callback so it does nothing once the command has ended.
    template <typename F> auto live(F f) {
        return [this, run = m_run, f](auto &&...arguments) mutable {
            if (run == m_run)
                f(std::forward<decltype(arguments)>(arguments)...);
        };
    }

    // Does a command that needs no thought. Otherwise calls back, with what to tell the model about it if anything was tried.
    void atOnce(const QString &command, const QJsonArray &open, const QString &active, std::function<void(const QString &note)> otherwise);
    void begin(const QString &command, const QJsonArray &open, const QString &active, const QString &note);
    void meant(const QString &command, const QJsonArray &open, const QString &active, std::function<void(const QString &)> then);
    void think();
    QString recap() const;
    QJsonArray heard();
    void setSaying(const QString &text);
    void execute(const QJsonArray &calls, int index, QJsonArray results);
    void perform(const QString &tool, const QJsonObject &input, Done done);
    void finish(const QString &answer);
    // Whether the command ends with this step if it works, so nobody will read what the window shows after it.
    bool ending(const QJsonObject &input) const { return !m_more && m_certain && !m_wrote && m_added.isEmpty() && !input["finish"].toString().trimmed().isEmpty(); }
    bool finishAhead(const QJsonObject &call, const Outcome &outcome, const QJsonArray &results);

    void windows(std::function<void(const QJsonArray &, const QString &)> then);
    void withWindow(const QString &address, Done failed, std::function<void(const QJsonObject &)> then);
    void read(const QString &window, const QString &name, int offset, bool words, Done done);
    void report(const QString &note, const QString &window, Done done, bool keepNumbers = false);
    void settled(const QString &window, const QString &before, const QString &last, int waited, Done then);
    void list(const QString &window, const QString &name, bool whole, bool words, const Outcome &outcome, Done done);
    void picture(const QString &window, Done done);
    void stepAside(const QString &window, std::function<void()> then);
    void typedText(const QString &window, std::function<void(const QString &)> then);
    void approve(const QJsonObject &window, const QString &what, const QString &why, bool needed, Done failed, std::function<void()> then);

    void openApp(const QJsonObject &input, Done done);
    void launch(const Apps::App &app, bool behind, std::function<void(const Outcome &, const QString &window)> then);
    void openUrl(const QJsonObject &input, Done done);
    void openFolder(const QJsonObject &input, Done done);
    void openWith(const QString &target, const QString &note, const QString &title, bool ending, Done done);
    void see(const QJsonObject &input, Done done);
    void press(const QJsonObject &input, Done done);
    void write(const QJsonObject &input, Done done);
    void type(const QJsonObject &input, Done done);
    void key(const QJsonObject &input, Done done);
    void point(const QJsonObject &input, bool scroll, Done done);
    void window(const QJsonObject &input, Done done);
    void arranged(const QString &action, const QString &window, int waited, std::function<void(bool)> then);

    static QJsonArray tools(bool phone, bool direct, bool page);
    void findOpened(const QHash<QString, QString> &before, const QString &expected, bool ending, int waited, std::function<void(const QString &)> then);
    static QString system();
    QJsonArray opening(const QString &command) const;
    bool openTarget(const QString &target);
    static QString describe(const QJsonArray &windows, const QString &active);
    void forgetElements();
    const Element *element(int number) const;

    Hands *m_hands;
    Brain *m_brain;
    int m_run = 0;
    int m_steps = 0;
    QString m_saying;
    bool m_busy = false;
    bool m_certain = true; // whether everything done in this turn is known to have worked
    bool m_wrote = false;    // whether a field was filled in during it, which only a message that arrived vouches for
    bool m_more = false; // whether the model asked for something else straight after this
    QVector<Exchange> m_log;
    QJsonArray m_messages;
    QJsonArray m_offered; // the tools in this conversation, which can't change during it
    struct Past {
        QString said, answer;
        bool finished = false;
    };
    QVector<Past> m_past; // the same conversation in words, for when the messages can't be carried on
    bool m_movedOn = false;
    QStringList m_added; // said by the user meanwhile, and not yet passed on
    QDateTime m_lastUsed;
    std::optional<Question> m_question;
    std::function<void(bool)> m_answered;
    int m_lastQuestion = 0;

    QVector<Element> m_elements;
    qsizetype m_numbered = 0; // how many were listed before these
    QHash<QString, QString> m_listed; // what each window last listed, to tell when it has changed
    QHash<QString, QString> m_told;   // the last list of each that the model was shown
    std::optional<Picture> m_picture;
    std::optional<QPointF> m_moved; // where a click was held back because the picture had changed
    QHash<QString, QString> m_typed; // what was typed into a window and not yet sent
    QSet<QString> m_searching;       // windows whose search or address field has the keyboard
};
