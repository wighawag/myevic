#include "myevic.h"
#include "pufflimit.h"
#include "dataflash.h"
#include "screens.h"
#include "timers.h"
#include "myrtc.h"

#include <time.h>

//=============================================================================

volatile int32_t ClockCorrection = 0;

//=============================================================================

static time_t ref_date = 0;
static int32_t adjustment = 0;

static volatile uint8_t int_cnt = 0;
static volatile int64_t adj_10k = 0;
static int32_t sleep_ticks = 0;

static uint16_t cache_flags;
static uint32_t spare_cache[16];

//=============================================================================

__myevic__ void RTC_IRQHandler()
{
	if ( RTC_GET_TICK_INT_FLAG() )
	{
		RTC_CLEAR_TICK_INT_FLAG();

		if ( int_cnt < 3 )
		{
			++int_cnt;

			adj_10k += (int64_t)RTCGetClockSpeed() - 32768;
		}
		else
		{
			adj_10k += ClockCorrection - 32768;
		}

		ClockCorrection = 0;
	}
}


//=============================================================================

static const char mon_days[] =
			   {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

__myevic__ time_t time_to_epoch ( const struct tm *ltm, int utcdiff )
{
	long tyears, tdays, leaps, utc_hrs;
	int i;

	tyears = ltm->tm_year - 70 ; // tm->tm_year is from 1900.
	leaps = (tyears + 2) / 4; // no of next two lines until year 2100.
	//i = (ltm->tm_year � 100) / 100;
	//leaps -= ( (i/4)*3 + i%4 );
	tdays = 0;
	for (i=0; i < ltm->tm_mon; i++) tdays += mon_days[i];

	tdays += ltm->tm_mday-1; // days of month passed.
	tdays = tdays + (tyears * 365) + leaps;

	utc_hrs = ltm->tm_hour + utcdiff; // for your time zone.
	return (tdays * 86400) + (utc_hrs * 3600) + (ltm->tm_min * 60) + ltm->tm_sec;
}

#define	YEAR0				1900			/* the first year */
#define	EPOCH_YR			1970			/* EPOCH = Jan 1 1970 00:00:00 */
#define	SECS_DAY			(24L * 60L * 60L)
#define	LEAPYEAR(year)		(!((year) %	4) && (((year) % 100) || !((year) %	400)))
#define	YEARSIZE(year)		(LEAPYEAR(year)	? 366 :	365)

static const char _ytab[2][12] = {
						{ 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 },
						{ 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 }	};

__myevic__ struct tm * epoch_to_time(struct tm *timep, register const time_t *timer)
{
	time_t time = *timer;
	register unsigned long dayclock, dayno;
	int year = EPOCH_YR;

	dayclock = (unsigned long)time % SECS_DAY;
	dayno = (unsigned long)time / SECS_DAY;

	timep->tm_sec = dayclock % 60;
	timep->tm_min = (dayclock % 3600) / 60;
	timep->tm_hour = dayclock / 3600;
	timep->tm_wday = (dayno + 4) % 7;       /* day 0 was a thursday */
	while (dayno >= YEARSIZE(year)) {
		dayno -= YEARSIZE(year);
		year++;
	}
	timep->tm_year = year - YEAR0;
	timep->tm_yday = dayno;
	timep->tm_mon = 0;
	while (dayno >= _ytab[LEAPYEAR(year)][timep->tm_mon]) {
		dayno -= _ytab[LEAPYEAR(year)][timep->tm_mon];
		timep->tm_mon++;
	}
	timep->tm_mday = dayno + 1;
	timep->tm_isdst = 0;

	return timep;
}

//=============================================================================

__myevic__ void RTCTimeToEpoch( time_t *t, const S_RTC_TIME_DATA_T *d )
{
	struct tm s;

	s.tm_year  = d->u32Year - RTC_YEAR2000 + 100;
	s.tm_mon   = d->u32Month - 1;
	s.tm_mday  = d->u32Day;
	s.tm_hour  = d->u32Hour;
	s.tm_min   = d->u32Minute;
	s.tm_sec   = d->u32Second;
	s.tm_yday  = 0;
	s.tm_wday  = 0;
	s.tm_isdst = 0;

	*t = time_to_epoch( &s, 0 );
}


__myevic__ void RTCEpochToTime( S_RTC_TIME_DATA_T *d, const time_t *t )
{
	struct tm s;

	epoch_to_time( &s, t );

	d->u32Year		= s.tm_year + RTC_YEAR2000 - 100;
	d->u32Month		= s.tm_mon + 1;
	d->u32Day		= s.tm_mday;
	d->u32Hour		= s.tm_hour;
	d->u32Minute	= s.tm_min;
	d->u32Second	= s.tm_sec;
	d->u32DayOfWeek	= s.tm_wday;
	d->u32TimeScale	= RTC_CLOCK_24;
}

//=============================================================================

// Which wait timed out in the last failed RTCSpareAccess(), for the puff
// limiter's diagnostic page: 1 = RWENF never cleared, 2 = RWENF never set
// after the key, 3 = SPRRWRDY never set. Only meaningful right after a
// failure.
static uint8_t rtc_fail_stage;

// s scales every timeout by 2^s. Stock callers pass 0, which is upstream's
// budget unchanged; only the limiter's seal retries ask for more.
__myevic__ int RTCEnableAccess( int s )
{
	// Wait RWENF bit is cleared
	// and enable RWENF bit (Access Enable bit) again

	int c;

	// Potential waiting time is 1024 RTC cycles
	// If the RTC is driven by the LIRC, it's 0.1024s
	// (at a nominal 10kHz; the LIRC is far from nominal, which is one
	// reason the limiter retries with a larger s.)
	rtc_fail_stage = 1;
	c = 102400 << s;
	while( ( RTC->RWEN & RTC_RWEN_RWENF_Msk ) )
	{
		if ( !--c ) return 0;
		CLK_SysTickDelay( 1 );
	}

	RTC->RWEN = RTC_WRITE_KEY;
	// Wait RWENF bit is set and user can access
	// the protected-register of RTC from now on
	rtc_fail_stage = 2;
	c = 10000 << s;
	while( !( RTC->RWEN & RTC_RWEN_RWENF_Msk ) )
	{
		if ( !--c ) return 0;
		CLK_SysTickDelay( 1 );
	}

	return 1;
}


__myevic__ int RTCSpareAccess( int s )
{
	int c;

	if ( !RTCEnableAccess( s ) )
		return 0;

	RTC->SPRCTL |= RTC_SPRCTL_SPRRWEN_Msk;

	rtc_fail_stage = 3;
	c = 10000 << s;
	while( !( RTC->SPRCTL & RTC_SPRCTL_SPRRWRDY_Msk ) )
	{
		if ( !--c ) return 0;
		CLK_SysTickDelay( 1 );
	}

	return 1;
}

__myevic__ void RTCWriteRegister( uint32_t r, uint32_t v )
{
	if ( !gFlags.rtcinit )
		return;

	if ( gFlags.noclock )
		return;

	if ( RTCSpareAccess( 0 ) )
	{
		RTC_WRITE_SPARE_REGISTER( r, v );

		cache_flags |= ( 1 << r );
		spare_cache[r] = v;
	}
}

__myevic__ uint32_t RTCReadRegister( uint32_t r )
{
	uint32_t v = 0;

	if ( cache_flags & ( 1 << r ) )
		return spare_cache[r];

	if ( !gFlags.rtcinit )
		return 0;

	if ( gFlags.noclock )
		return 0;

	if ( RTCSpareAccess( 0 ) )
	{
		v = RTC_READ_SPARE_REGISTER( r );

		cache_flags |= ( 1 << r );
		spare_cache[r] = v;
	}

	return v;
}

//-----------------------------------------------------------------------------
// Puff limiter support. Everything above caches spare registers forever
// and reports no errors, which is fine for the stock counters but means a
// dropped write is invisible. These two exist so the clock seal can be
// checked against the hardware itself.
//-----------------------------------------------------------------------------

// Read spare register r from the hardware, ignoring and NOT updating the
// cache, with timeouts scaled by 2^s. Returns 0 and stores the value on
// success, else the failing stage (1-3 as rtc_fail_stage, 5 = no RTC).
__myevic__ int RTCReadRegisterRaw( uint32_t r, uint32_t *v, int s )
{
	if ( gFlags.noclock || !gFlags.rtcinit )
		return 5;

	if ( !RTCSpareAccess( s ) )
		return rtc_fail_stage;

	*v = RTC_READ_SPARE_REGISTER( r );
	return 0;
}

// Report what the cache holds for r. Returns 1 and stores the value if r
// is cached, 0 if the next RTCReadRegister() would go to the hardware.
__myevic__ int RTCCachedRegister( uint32_t r, uint32_t *v )
{
	if ( !( cache_flags & ( 1 << r ) ) )
		return 0;

	*v = spare_cache[r];
	return 1;
}

// Write v to spare register r and confirm it by reading the hardware back,
// past the cache. Try n uses timeouts scaled by 2^(n-1); the read-back's own
// access wait (RWENF has to lapse again first) gives the write time to land
// in the RTC domain before it is checked.
//
// The cache entry is dropped before the first try and set again only from
// a verified write. A failed seal therefore can never leave a stale "good"
// value in RAM: the next RTCReadRegister() asks the hardware, and whatever
// the hardware really holds decides.
//
// Returns the try that verified (1..tries), or minus the failing stage of
// the last try: -1..-3 as rtc_fail_stage, -4 = read back a different
// value, -5 = no RTC.
__myevic__ int RTCWriteRegisterVerified( uint32_t r, uint32_t v, int tries )
{
	uint32_t rb;
	int s, e;

	if ( gFlags.noclock || !gFlags.rtcinit )
		return -5;

	cache_flags &= ~( 1 << r );

	e = 4;
	for ( s = 0 ; s < tries ; ++s )
	{
		if ( !RTCSpareAccess( s ) )
		{
			e = rtc_fail_stage;
			continue;
		}

		RTC_WRITE_SPARE_REGISTER( r, v );

		e = RTCReadRegisterRaw( r, &rb, s );
		if ( e ) continue;

		if ( rb == v )
		{
			cache_flags |= ( 1 << r );
			spare_cache[r] = v;
			return s + 1;
		}

		e = 4;
	}

	return -e;
}

__myevic__ void RTCSetReferenceDate( time_t *t )
{
	ref_date = *t;

	RTCWriteRegister( RTCSPARE_REF_DATE, ref_date );
}

__myevic__ time_t RTCGetReferenceDate()
{
	if ( !ref_date )
	{
		ref_date = RTCReadRegister( RTCSPARE_REF_DATE );
	}
	return ref_date;
}

__myevic__ void RTCSetClockSpeed( const unsigned int cs )
{
	dfClkRatio = cs;
	UpdateDFTimer = 50;
}

__myevic__ unsigned int RTCGetClockSpeed()
{
	if ( ! dfClkRatio )
	{
		dfClkRatio = RTC_DEF_CLK_RATIO;
		UpdateDFTimer = 50;
	}
	return dfClkRatio;
}

//=============================================================================

__myevic__ void RTCStart( S_RTC_TIME_DATA_T *d )
{
	register int rtccnt;
	uint32_t rtcclk;

	SYS_UnlockReg();

	if ( !dfStatus.x32off && gFlags.has_x32 )
	{
		if ( !( CLK->STATUS & CLK_STATUS_LXTSTB_Msk ) )
		{
			//  32.768kHz external crystal
			SYS->GPF_MFPL &= ~(SYS_GPF_MFPL_PF0MFP_Msk|SYS_GPF_MFPL_PF1MFP_Msk);
			SYS->GPF_MFPL |=  (SYS_GPF_MFPL_PF0MFP_X32_OUT|SYS_GPF_MFPL_PF1MFP_X32_IN);

			CLK_EnableXtalRC( CLK_PWRCTL_LXTEN_Msk );
			if ( CLK_WaitClockReady( CLK_STATUS_LXTSTB_Msk ) )
			{
				rtcclk = CLK_CLKSEL3_RTCSEL_LXT;
			}
			else
			{
				gFlags.has_x32 = 0;
			}
		}
	}
	else
	{
		gFlags.has_x32 = 0;
	}

	if ( !gFlags.has_x32 )
	{
		CLK_DisableXtalRC( CLK_PWRCTL_LXTEN_Msk );

		// Enable LIRC 10kHz clock
		if ( !( CLK->STATUS & CLK_STATUS_LIRCSTB_Msk ) )
		{
			CLK_EnableXtalRC( CLK_PWRCTL_LIRCEN_Msk );
			CLK_WaitClockReady( CLK_STATUS_LIRCSTB_Msk );
		}

		rtcclk = CLK_CLKSEL3_RTCSEL_LIRC;
	}

	CLK_EnableModuleClock( RTC_MODULE );
	CLK_SetModuleClock( RTC_MODULE, rtcclk, 0 );

	// Try to Open RTC
	rtccnt = 10000;	// Give it plenty of time
	RTC->INIT = RTC_INIT_KEY;
	if ( RTC->INIT != RTC_INIT_ACTIVE_Msk )
	{
		RTC->INIT = RTC_INIT_KEY;
		while ( RTC->INIT != RTC_INIT_ACTIVE_Msk )
		{
			if (!--rtccnt)
				break;
			CLK_SysTickDelay( 1 );
		}
	}

	if ( !rtccnt )
	{
		// Failed to open the RTC.
		// Should not occur if the X32 works.
		if ( gFlags.has_x32 )
		{
			// Disable X32 and retry.
			gFlags.has_x32 = 0;
			RTCStart( d );
			return;
		}
		else
		{
			// RTC should always accept to be opened
			// with the LIRC.
			// Real hardware error.
			// No clock available.
			gFlags.noclock = 1;
			return;
		}
	}

	// Check that everything works fine with the X32 crystal.
	// If not, revert to the LIRC.
	if ( gFlags.has_x32 )
	{
		// Checking that we correctly get access to the RTC registers
		// should be a good test.
		if ( !RTCEnableAccess( 0 ) )
		{
			// In case we did not acces to the protected registers,
			// disable X32 usage and  re-init the RTC with the LIRC.
			gFlags.has_x32 = 0;
			RTCStart( d );
			return;
		}
	}
	else
	{
		RTC_32KCalibration( 3276800 );
	}

	SYS_LockReg();

	if ( d )
	{
		SetRTC( d );
	}

	if ( !gFlags.has_x32 )
	{
		RTC_EnableInt( RTC_INTEN_TICKIEN_Msk );
		NVIC_EnableIRQ( RTC_IRQn );
	}
}


//=============================================================================

// Load a time into the RTC WITHOUT touching the puff limiter's seal.
// Returns 0 if there is no clock to set. SetRTC() is this plus the seal;
// RTCAdjustClock() uses this alone, see there.
__myevic__ static int RTCSetTime( S_RTC_TIME_DATA_T *rtd )
{
	time_t t;

	if ( !gFlags.rtcinit )
		return 0;

	if ( gFlags.noclock )
		return 0;

	__set_PRIMASK( 1 );

	RTC_SetDateAndTime( rtd );

	RTCTimeToEpoch( &t, rtd );
	RTCSetReferenceDate( &t );

	ClockCorrection = 0;
	adjustment = 0;

	adj_10k = 0;
	sleep_ticks = 0;

	__set_PRIMASK( 0 );

	return 1;
}

__myevic__ void SetRTC( S_RTC_TIME_DATA_T *rtd )
{
	if ( !RTCSetTime( rtd ) )
		return;

	// Seal the clock for the puff limiter. This is the ONLY place the seal is
	// written, and deliberately so: it must mean "a human or evic-usb set this
	// time", not merely "the RTC is ticking". Sealing anywhere else, above all
	// at boot, would re-bless a clock that had just been reset by power loss,
	// which is the exact situation the seal exists to detect.
	PLSealClock();
}


//=============================================================================

__myevic__ void GetRTC( S_RTC_TIME_DATA_T *rtd )
{
	time_t t, ref;
	uint32_t cs;
	uint64_t d;

	if ( gFlags.noclock || !gFlags.rtcinit )
	{
		MemClear( rtd, sizeof( *rtd ) );
		return;
	}

	RTC_GetDateAndTime( rtd );

	if ( ( !gFlags.has_x32 ) || ( adjustment != 0 ) )
	{
		RTCTimeToEpoch( &t, rtd );

		if ( !gFlags.has_x32 )
		{
			ref = RTCGetReferenceDate();
			cs  = RTCGetClockSpeed();

			d  = 32768ull * ( t - ref - sleep_ticks );
			d += (int64_t)ClockCorrection + adj_10k;
			d += (int64_t)sleep_ticks * cs;
			d /= 10000;

			t  = ref + d;
		}

		t += adjustment;

		RTCEpochToTime( rtd, &t );
	}
}


//=============================================================================

__myevic__ void RTCAdjustClock( int seconds )
{
	if ( !gFlags.rtcinit )
		return;

	if ( gFlags.noclock )
		return;

	if ( seconds )
	{
		adjustment += seconds;
	}
	else
	{
		int adj;
		time_t ref, t;
		int64_t adj_frac;
		S_RTC_TIME_DATA_T rtd;

		adj = adjustment;
		ref = RTCGetReferenceDate();

		GetRTC( &rtd );
		adj_frac = ( adj_10k + ClockCorrection ) % 10000;
		// Re-load the RTC with the time it already shows, folding in the
		// drift correction. This must NOT seal: it runs on its own on every
		// deep sleep of a box without the 32kHz crystal (RTCSleep()) and on
		// USB reboot, so sealing here would re-bless a clock that had just
		// been reset by a battery pull. The seal is left exactly as it was,
		// since writing the date does not touch the spare registers.
		RTCSetTime( &rtd );
		adj_10k = adj_frac;

		if ( gFlags.has_x32 )
		{
			RTCTimeToEpoch( &t, &rtd );

			int dt1 = t - ref;
			int dt2 = t + adj - ref;

			if ( dt1 <= 0 || dt2 <= 0 ) return;

			uint64_t f1 =
				  (((( RTC->FREQADJ & RTC_FREQADJ_INTEGER_Msk )
						>> RTC_FREQADJ_INTEGER_Pos )
							+ RTC_FCR_REFERENCE ) * 100 )
				+ ((( RTC->FREQADJ & RTC_FREQADJ_FRACTION_Msk )
						>> RTC_FREQADJ_FRACTION_Pos ) * 100) / 60;

			int32_t f2 = f1 * dt2 / dt1;

			RTC_32KCalibration( f2 );
		}
	}
}


//=============================================================================

__myevic__ time_t RTCGetEpoch( time_t *t )
{
	time_t e;
	S_RTC_TIME_DATA_T rtd;

	GetRTC( &rtd );
	RTCTimeToEpoch( &e, &rtd );
	if ( t ) *t = e;
	return e;
}


//=============================================================================

__myevic__ void RTCSleep()
{
	if ( !gFlags.rtcinit )
		return;

	if ( gFlags.noclock )
		return;

	if ( gFlags.light_sleep )
		return;

	if ( gFlags.has_x32 )
		return;

	RTC_DisableInt( RTC_INTEN_TICKIEN_Msk );
	RTCAdjustClock( 0 );
}


__myevic__ void RTCWakeUp()
{
	if ( !gFlags.rtcinit )
		return;

	if ( gFlags.noclock )
		return;

	if ( gFlags.light_sleep )
		return;

	if ( gFlags.has_x32 )
		return;

	S_RTC_TIME_DATA_T rtd;
	time_t ref, t;

	RTC_GetDateAndTime( &rtd );
	RTCTimeToEpoch( &t, &rtd );
	ref = RTCGetReferenceDate();

	sleep_ticks = ( t - ref );
	int_cnt = 0;

	RTC_EnableInt( RTC_INTEN_TICKIEN_Msk );
}

