#pragma once
#include <QAbstractEventDispatcher>
#include <QApplication>
#include <QDebug>
#include <QDialog>
#include <QElapsedTimer>
#include <QPointer>
#include <QScopeGuard>
#include <QThread>
#include <QTimer>
#include <QWindow>
#include <functional>
#include <memory>
namespace cad::test {
// A native widget constructor can process events before exec() starts. Poll
// readiness instead of consuming a one-shot callback before the modal exists.
//
// Two native-session stalls are bounded here, both seen only as a test that stopped
// making progress until QtTest's 300 s function timeout:
//  - a matching dialog that is visible inside its exec() loop but whose window Cocoa
//    never reports as exposed. After 2 s the action runs anyway: it drives the
//    dialog's widgets directly and needs no exposed window. The wait is logged.
//  - a dialog the action closed whose exec() loop missed the wake-up, because a
//    nested test wait consumed Cocoa's interrupt. The enclosing loop is interrupted
//    again every 20 ms, for up to 5 s, until it has returned.
inline std::unique_ptr<QTimer> whenModal(QObject *owner, std::function<void(QDialog *)> action,
                                         QString objectName = {}) {
    auto timer = std::make_unique<QTimer>();
    auto *poll = timer.get();
    poll->setInterval(5);
    poll->setTimerType(Qt::PreciseTimer);
    int beforeLoop = QThread::currentThread()->loopLevel();
    QObject::connect(
        poll, &QTimer::timeout, owner,
        [poll, action = std::move(action), objectName, beforeLoop, ticks = 0,
         unexposed = QElapsedTimer()]() mutable {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            bool exposed = dialog && dialog->windowHandle() && dialog->windowHandle()->isExposed();
            if (qEnvironmentVariableIsSet("CAD_MODAL_TRACE") && (++ticks == 1 || ticks == 100))
                qInfo() << "Modal readiness" << beforeLoop << QThread::currentThread()->loopLevel()
                        << (dialog ? dialog->objectName() : QString("none"))
                        << (dialog && dialog->isVisible()) << exposed;
            if (QThread::currentThread()->loopLevel() <= beforeLoop || !dialog ||
                !dialog->isVisible() ||
                (!objectName.isEmpty() && dialog->objectName() != objectName)) {
                unexposed.invalidate();
                return;
            }
            if (!exposed) {
                if (!unexposed.isValid())
                    unexposed.start();
                if (unexposed.elapsed() < 2000)
                    return;
                qWarning() << "Modal" << dialog->objectName()
                           << "visible but not exposed after 2 s; acting on its widgets";
            }
            poll->stop();
            if (qEnvironmentVariableIsSet("CAD_MODAL_TRACE"))
                qInfo() << "Modal action entered" << dialog->objectName();
            auto close = qScopeGuard([&] {
                if (dialog->isVisible())
                    dialog->reject();
            });
            action(dialog);
            if (qEnvironmentVariableIsSet("CAD_MODAL_TRACE"))
                qInfo() << "Modal action returned" << dialog->objectName() << dialog->isVisible();
            // Nested test waits can consume Cocoa's close interrupt. Keep waking the
            // enclosing event loop until the dialog's exec() has returned; its exit state
            // remains owned by QDialog, so this cannot accept or close a visible editor.
            auto *wake = new QTimer;
            wake->setInterval(20);
            QPointer<QDialog> watched(dialog);
            QObject::connect(
                wake, &QTimer::timeout, wake, [wake, watched, beforeLoop, n = 0]() mutable {
                    bool open = watched && watched->isVisible();
                    if (open || QThread::currentThread()->loopLevel() <= beforeLoop || ++n > 250) {
                        wake->deleteLater();
                        return;
                    }
                    QAbstractEventDispatcher::instance()->interrupt();
                });
            if (!dialog->isVisible()) {
                QAbstractEventDispatcher::instance()->interrupt();
                wake->start();
            } else
                wake->deleteLater();
        });
    poll->start();
    return timer;
}
} // namespace cad::test
