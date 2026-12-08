#pragma once
#include "Database.hpp"
#include <QString>
#include <memory>
namespace cad::storage {
QString fileIdentity(QString path);
QString canonicalDestination(QString path);
QString recoveryRoot(QString path, bool initializeDevelopment = false);
void flushFile(QString path, bool directory = false);
void publish(QString source, QString destination);
void publishNew(QString source, QString destination);
void spaceFor(QString directory, qint64 bytes);
// A uniquely named file that is about to be renamed into place. Unlike QTemporaryFile it keeps
// no open handle: Windows refuses to rename or delete a file while such a handle exists, and
// QTemporaryFile keeps one even after close(). Removed on destruction unless kept.
class StagedFile {
    QString pattern, name;
    bool remove = true;

  public:
    explicit StagedFile(QString pattern);
    ~StagedFile();
    StagedFile(const StagedFile &) = delete;
    bool open();
    QString fileName() const {
        return name;
    }
    void setAutoRemove(bool enabled) {
        remove = enabled;
    }
};
class Lock {
    struct Impl;
    std::unique_ptr<Impl> impl;

  public:
    Lock(QString directory, QString identity);
    ~Lock();
    Lock(const Lock &) = delete;
};
struct DestinationLocks {
    QString path;
    std::unique_ptr<Lock> name, file;
    DestinationLocks(QString root, QString destination);
};
} // namespace cad::storage
