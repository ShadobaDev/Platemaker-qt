#pragma once

#include <platemaker/infrastructure/control/cancellation_token.hpp>

#include <QString>

#include <cstdint>
#include <functional>

class QWidget;

//! How a job run behind a progress dialog ended: finished, cancelled (neither set), or failed.
struct Outcome {
    bool    finished = false;
    QString error;
};

//! How far a job is, as it says it: @p done of @p total, in what it counts by.
using Progress = std::function<void(std::uint64_t done, std::uint64_t total)>;

/**
 * Runs \p job on a worker behind a window-modal progress dialog with a Cancel button, and waits for it.
 * \p job reports through the progress sink it is handed, checks the token between its parts, and returns false
 * when it was cancelled; an exception it throws becomes the outcome's error.
 */
Outcome behindProgress(QWidget *parent, const QString &label,
                       std::function<bool(const Progress &, const Platemaker::Infrastructure::CancellationToken *)> job);
