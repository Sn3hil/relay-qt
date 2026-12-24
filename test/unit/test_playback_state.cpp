#include "core/PlaybackState.h"

#include <QtTest/QtTest>

using namespace relay::core;

class TestPlaybackState : public QObject {
    Q_OBJECT

private slots:
    void resumeFollowsRelayThresholds() {
        QCOMPARE(computeResumeSeconds(425.9, 1400.0, false), 425);
        QCOMPARE(computeResumeSeconds(425.9, 1400.0, true), 0);
        QCOMPARE(computeResumeSeconds(1392.0, 1400.0, false), 0); // within 10s of end
        QCOMPARE(computeResumeSeconds(0.0, 1400.0, false), 0);
        QCOMPARE(computeResumeSeconds(120.0, 0.0, false), 0);

        QCOMPARE(formatStartTimeArg(425), QStringLiteral("425"));
        QCOMPARE(formatStartTimeArg(0), QStringLiteral("00:00"));
    }

    void completedAndNextEpisodePrefetchThresholds() {
        QVERIFY(!shouldMarkCompleted(1300.0, 1400.0));
        QVERIFY(shouldMarkCompleted(1340.0, 1400.0));
        QVERIFY(shouldMarkCompleted(1399.0, 1400.0));

        QVERIFY(!shouldPrefetchNextEpisode(MediaKind::Movie, 1380.0, 1400.0, false));
        QVERIFY(!shouldPrefetchNextEpisode(MediaKind::TvEpisode, 1350.0, 1400.0, false));
        QVERIFY(shouldPrefetchNextEpisode(MediaKind::TvEpisode, 1360.0, 1400.0, false));
        QVERIFY(!shouldPrefetchNextEpisode(MediaKind::TvEpisode, 1370.0, 1400.0, true));
    }
};

QTEST_MAIN(TestPlaybackState)
#include "test_playback_state.moc"
