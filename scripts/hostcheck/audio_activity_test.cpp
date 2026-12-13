#include <cassert>
#include <cstdio>
#include "../../src/platform/bare_audio_activity.h"
#include "../../src/platform/governor_policy.h"
int main()
{
	bare_audio::PcmActivity activity;
	const int16_t silence[4] = {0, 0, 0, 0};
	const int16_t quiet[4] = {1, -1, 15, -15};
	const int16_t tone[4] = {0, 0, 1000, -1000};
	activity.Observe(silence, 2, 0);
	assert(!activity.Recent(0));
	activity.Observe(quiet, 2, 100);
	assert(!activity.Recent(100));
	activity.Observe(tone, 2, 200);
	assert(activity.Recent(200) && activity.Recent(1500199));
	activity.Observe(silence, 2, 1000000);
	assert(!activity.Recent(1500200));
	assert(governor::AudioTarget(true, 0, 2, 45, 80) == 1); // Pi 3 respects its ceiling
	assert(governor::AudioTarget(true, 0, 3, 45, 80) == 2);
	assert(governor::AudioTarget(false, 2, 3, 45, 80) == -1);
	assert(governor::AudioTarget(true, 2, 3, 80, 80) == 1); // thermal veto still wins
	assert(governor::AudioTarget(true, 0, 3, 85, 80) == 0);
	std::puts("Audio activity: silent PCM idles, audible PCM keeps CPU margin, thermal veto respected");
}
