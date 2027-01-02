using System;
using System.Diagnostics;
using System.Diagnostics.CodeAnalysis;
using System.Globalization;
using System.Runtime.InteropServices;
using System.Text;
using Godot.NativeInterop;

#nullable enable

namespace Godot
{
    /// <summary>
    /// One moment, such as 24 December 2026 at 18:30, or no date yet. It is exact to one microsecond.
    /// Inside it is UTC, its parts are in the time zone of the device.
    /// The range is 1 January of year 1 to 31 December 9999 in UTC. A date out of range stays
    /// at the earliest or latest one, with an error.
    /// </summary>
    [Serializable]
    [StackTraceHidden] // Errors name the line of the caller.
    [StructLayout(LayoutKind.Sequential, Size = 16)] // 32-bit x86 outside of Windows would make it 12 bytes.
    public struct DateTime : IEquatable<DateTime>, IComparable<DateTime>
    {
        /// <summary>
        /// For <c>offsetMinutes</c>: the time zone of the device.
        /// </summary>
        public const long LocalTime = int.MinValue;

        /// <summary>
        /// For <c>offsetMinutes</c>: UTC.
        /// </summary>
        public const long Utc = 0;

        private const long MicrosecondsPerMillisecond = 1000;
        private const long MicrosecondsPerSecond = 1000 * MicrosecondsPerMillisecond;
        private const long MicrosecondsPerMinute = 60 * MicrosecondsPerSecond;
        private const long MicrosecondsPerHour = 60 * MicrosecondsPerMinute;
        private const long MicrosecondsPerDay = 24 * MicrosecondsPerHour;

        // The range of years 1 to 9999, the same as in .NET.
        private const long MinMicroseconds = -62135596800000000;
        private const long MaxMicroseconds = 253402300799999999;

        private const long MaxOffsetMinutes = 14 * 60;
        private const long OffsetStep = 15;

        // More than the whole range, in microseconds and in days. Every sum with them fits into 64 bits.
        private const long MaxStep = 1000000000000000000;
        private const long MaxDays = 4000000;

        // The layout of `godot_date_time` in C++: an `int64_t` and a `bool`. All zeros are an empty date.
        private long _unixMicroseconds;
        private godot_bool _isSet; // Not a `bool`: a struct with one is not blittable, so it cannot cross to the engine by value.

        private readonly bool IsSet => _isSet.ToBool();

        /// <summary>
        /// The year in local time, 1 to 9999. 0 if the date is empty.
        /// Setting it replaces only this part. 29 February gives 28 February if the year has none.
        /// A number outside 1 to 9999 or an empty date changes nothing, with an error.
        /// </summary>
        /// <value>18:30 on 24 December 2026 gives <c>2026</c>.</value>
        public long Year
        {
            readonly get => IsSet ? ToClock(LocalTime).Year : 0;
            set => SetDatePart("year", value, 9999, value, Month, Day);
        }

        /// <summary>
        /// The month in local time, 1 to 12, as in <see cref="Time.Month"/>. 0 if the date is empty.
        /// Setting it replaces only this part. If the month is too short, the last day counts.
        /// A number outside 1 to 12 or an empty date changes nothing, with an error.
        /// </summary>
        /// <value>18:30 on 24 December 2026 gives <c>12</c>.</value>
        public long Month
        {
            readonly get => IsSet ? ToClock(LocalTime).Month : 0;
            set => SetDatePart("month", value, 12, Year, value, Day);
        }

        /// <summary>
        /// The day of the month in local time, 1 to 31. 0 if the date is empty.
        /// Setting it replaces only this part. For a date kept in UTC, use <see cref="ChangeDate"/>.
        /// A day the month does not have or an empty date changes nothing, with an error.
        /// </summary>
        /// <value>18:30 on 24 December 2026 gives <c>24</c>.</value>
        public long Day
        {
            readonly get => IsSet ? ToClock(LocalTime).Day : 0;
            set => SetDatePart("day", value, IsSet ? DaysInMonth(Year, Month) : 31, Year, Month, value);
        }

        /// <summary>
        /// The hour in local time, 0 to 23. 0 if the date is empty.
        /// Setting it replaces only this part.
        /// A number outside 0 to 23 or an empty date changes nothing, with an error.
        /// </summary>
        /// <value>18:30 on 24 December 2026 gives <c>18</c>.</value>
        public long Hour
        {
            readonly get => IsSet ? ToClock(LocalTime).Hour : 0;
            set => SetTimePart("hour", value, 24, MicrosecondsPerHour);
        }

        /// <summary>
        /// The minute in local time, 0 to 59. 0 if the date is empty.
        /// Setting it replaces only this part. To go on by 90 minutes, use <see cref="AddMinutes"/>.
        /// A number outside 0 to 59 or an empty date changes nothing, with an error.
        /// </summary>
        /// <value>18:30 on 24 December 2026 gives <c>30</c>.</value>
        public long Minute
        {
            readonly get => IsSet ? ToClock(LocalTime).Minute : 0;
            set => SetTimePart("minute", value, 60, MicrosecondsPerMinute);
        }

        /// <summary>
        /// The second, 0 to 59. Leap seconds do not exist here. 0 if the date is empty.
        /// Setting it replaces only this part.
        /// A number outside 0 to 59 or an empty date changes nothing, with an error.
        /// </summary>
        /// <value>18:30:12 gives <c>12</c>.</value>
        public long Second
        {
            readonly get => IsSet ? ToClock(LocalTime).Second : 0;
            set => SetTimePart("second", value, 60, MicrosecondsPerSecond);
        }

        /// <summary>
        /// The milliseconds part, 0 to 999. 0 if the date is empty.
        /// Setting it replaces only this part.
        /// A number outside 0 to 999 or an empty date changes nothing, with an error.
        /// </summary>
        /// <value>18:30:00.002400 gives <c>2</c>.</value>
        public long Millisecond
        {
            readonly get => IsSet ? ToClock(LocalTime).Millisecond : 0;
            set => SetTimePart("millisecond", value, 1000, MicrosecondsPerMillisecond);
        }

        /// <summary>
        /// The microseconds part, 0 to 999. For fractions of a second, read <see cref="Millisecond"/> first.
        /// 0 if the date is empty.
        /// Setting it replaces only this part.
        /// A number outside 0 to 999 or an empty date changes nothing, with an error.
        /// </summary>
        /// <value>18:30:00.002400 gives <c>400</c>.</value>
        public long Microsecond
        {
            readonly get => IsSet ? ToClock(LocalTime).Microsecond : 0;
            set => SetTimePart("microsecond", value, 1000, 1);
        }

        /// <summary>
        /// The day of the week in local time, as in <see cref="Time.Weekday"/>: Sunday is 0.
        /// An empty date also gives 0, ask <see cref="IsEmpty"/> first.
        /// </summary>
        /// <value>24 December 2026 is a Thursday and gives <c>4</c>.</value>
        public readonly long Weekday => IsSet ? (long)ToClock(LocalTime).DayOfWeek : 0;

        /// <summary>
        /// Seconds since 1 January 1970, 00:00 UTC, with fractions, as in <see cref="Time.GetUnixTimeFromSystem"/>.
        /// An empty date also gives 0, ask <see cref="IsEmpty"/> first.
        /// </summary>
        /// <value>17:30 UTC on 24 December 2026 gives <c>1798133400.0</c>.</value>
        public readonly double UnixTime => (double)_unixMicroseconds / MicrosecondsPerSecond;

        /// <summary>
        /// The whole value: microseconds since 1 January 1970, 00:00 UTC, negative before that.
        /// This is the stored number, so it is exact.
        /// An empty date also gives 0, ask <see cref="IsEmpty"/> first.
        /// </summary>
        /// <value>17:30 UTC on 24 December 2026 gives <c>1798133400000000</c>.</value>
        public readonly long UnixMicroseconds => _unixMicroseconds;

        /// <summary>
        /// Constructs a copy of the given <see cref="DateTime"/>.
        /// </summary>
        /// <param name="from">The date to copy.</param>
        public DateTime(DateTime from)
        {
            this = from;
        }

        /// <summary>
        /// Constructs that day at 00:00 in local time.
        /// Invalid input such as 30 February gives an empty date, with an error.
        /// </summary>
        /// <param name="year">The year, 1 to 9999.</param>
        /// <param name="month">The month, 1 to 12.</param>
        /// <param name="day">The day of the month, from 1.</param>
        public DateTime(long year, long month, long day)
        {
            this = FromParts(year, month, day);
        }

        /// <summary>
        /// Constructs that moment in local time. In another zone, use <see cref="FromParts"/>.
        /// Invalid input such as hour 25 gives an empty date, with an error.
        /// </summary>
        /// <param name="year">The year, 1 to 9999.</param>
        /// <param name="month">The month, 1 to 12.</param>
        /// <param name="day">The day of the month, from 1.</param>
        /// <param name="hour">The hour, 0 to 23.</param>
        /// <param name="minute">The minute, 0 to 59.</param>
        /// <param name="second">The second, 0 to 59.</param>
        public DateTime(long year, long month, long day, long hour, long minute, long second)
        {
            this = FromParts(year, month, day, hour, minute, second);
        }

        /// <summary>
        /// Constructs a date from ISO 8601 text, the same as <see cref="Parse"/>. A text without an offset is in local time.
        /// An empty text gives an empty date. Invalid input such as <c>24.12.2026</c> too, with an error.
        /// </summary>
        /// <param name="text">The text to read, such as <c>2026-12-24T17:30:00Z</c>.</param>
        public DateTime(string text)
        {
            this = Parse(text);
        }

        /// <summary>
        /// Creates a date from its parts in any zone. With <see cref="Utc"/> it is the same moment for all players.
        /// A clock time that the clocks skip moves on: 02:30 becomes 03:30. One that comes twice means the first one.
        /// Invalid input such as 30 February, hour 25 or an offset that no zone has gives an empty date, with an error.
        /// </summary>
        /// <param name="year">The year, 1 to 9999.</param>
        /// <param name="month">The month, 1 to 12.</param>
        /// <param name="day">The day of the month, from 1.</param>
        /// <param name="hour">The hour, 0 to 23.</param>
        /// <param name="minute">The minute, 0 to 59.</param>
        /// <param name="second">The second, 0 to 59.</param>
        /// <param name="offsetMinutes">
        /// The distance to UTC, -840 to 840 in steps of 15: <see cref="Utc"/>, 60 for +01:00
        /// or <see cref="LocalTime"/>.
        /// </param>
        /// <returns>The date, or an empty one.</returns>
        public static DateTime FromParts(long year, long month, long day, long hour = 0, long minute = 0, long second = 0, long offsetMinutes = LocalTime)
        {
            if (!IsOffset(offsetMinutes))
            {
                GD.PushError($"Cannot create a DateTime with an offset of {offsetMinutes} minutes, no time zone has it. The date is empty.");
                return default;
            }

            if (!IsDay(year, month, day) || hour is < 0 or > 23 || minute is < 0 or > 59 || second is < 0 or > 59)
            {
                GD.PushError($"Cannot create a DateTime from year {year}, month {month}, day {day}, hour {hour}, minute {minute}, second {second}. The date is empty.");
                return default;
            }

            var clock = new System.DateTime((int)year, (int)month, (int)day, (int)hour, (int)minute, (int)second);
            return FromUnixMicroseconds(ClockToUtc(ToMicroseconds(clock), offsetMinutes));
        }

        /// <summary>
        /// Creates a date from seconds since 1 January 1970, 00:00 UTC, as
        /// <see cref="FileAccess.GetModifiedTime(string)"/> and most servers give them.
        /// A value out of range gives the earliest or latest date, <see cref="double.NaN"/> an empty date,
        /// both with an error.
        /// </summary>
        /// <param name="unixTime">The seconds, rounded to the nearest microsecond.</param>
        /// <returns>The date.</returns>
        public static DateTime FromUnixTime(double unixTime)
        {
            if (double.IsNaN(unixTime))
            {
                GD.PushError("Cannot create a DateTime from NAN, it is empty.");
                return default;
            }

            // Half a microsecond is rounded away from zero, as in C++. 1e18 is out of range and fits into 64 bits.
            double microseconds = Math.Round(unixTime * MicrosecondsPerSecond, MidpointRounding.AwayFromZero);
            return FromUnixMicroseconds((long)Math.Clamp(microseconds, -1e18, 1e18));
        }

        /// <summary>
        /// Creates a date from microseconds since 1 January 1970, 00:00 UTC, the exact way back
        /// from <see cref="UnixMicroseconds"/>. 0 is 1 January 1970, not an empty date.
        /// A value out of range gives the earliest or latest date, with an error.
        /// </summary>
        /// <param name="unixMicroseconds">The microseconds, negative before 1970.</param>
        /// <returns>The date.</returns>
        public static DateTime FromUnixMicroseconds(long unixMicroseconds)
        {
            DateTime date = default;
            date._unixMicroseconds = Limit(unixMicroseconds);
            date._isSet = godot_bool.True;
            return date;
        }

        /// <summary>
        /// The current date and time of the device. It is the same moment in every zone.
        /// The player can change the clock of the device, so ask a server when a reward depends on it.
        /// To measure code, use <see cref="Time.GetTicksUsec"/>: this clock can jump.
        /// </summary>
        /// <returns>The current moment.</returns>
        public static DateTime Now() => FromUnixMicroseconds(ToMicroseconds(System.DateTime.UtcNow));

        /// <summary>
        /// How many days the month has: February 2028 gives 29.
        /// A month outside 1 to 12 or a year outside 1 to 9999 gives 0, with an error.
        /// </summary>
        /// <param name="year">The year, 1 to 9999.</param>
        /// <param name="month">The month, 1 to 12.</param>
        /// <returns>The number of days, 28 to 31, or 0.</returns>
        public static long DaysInMonth(long year, long month)
        {
            if (!IsMonth(year, month))
            {
                GD.PushError($"There is no month {month} in year {year}, it has 0 days.");
                return 0;
            }

            return System.DateTime.DaysInMonth((int)year, (int)month);
        }

        /// <summary>
        /// Returns <see langword="true"/> if there is no date: a new <see cref="DateTime"/>,
        /// or the result of a wrong date.
        /// </summary>
        /// <returns>Whether or not the date is empty.</returns>
        public readonly bool IsEmpty() => !IsSet;

        /// <summary>
        /// The first moment of the day, usually 00:00. Compare two of them to find out if they are the same day.
        /// An empty date stays empty, without an error.
        /// An offset that no zone has gives an empty date, with an error.
        /// </summary>
        /// <param name="offsetMinutes">
        /// The distance to UTC, -840 to 840 in steps of 15: <see cref="Utc"/>, 60 for +01:00
        /// or <see cref="LocalTime"/>.
        /// </param>
        /// <returns>The start of the day in that zone.</returns>
        public readonly DateTime StartOfDay(long offsetMinutes = LocalTime)
        {
            if (!IsOffset(offsetMinutes))
            {
                GD.PushError($"Cannot get the start of the day with an offset of {offsetMinutes} minutes, no time zone has it. The date is empty.");
                return default;
            }

            if (!IsSet)
            {
                return default;
            }

            // The day starts in the zone the date shows: that is UTC where the clock would leave the range.
            long shownZone = ToShownZone(_unixMicroseconds, offsetMinutes);
            long midnight = ToMicroseconds(ToClock(offsetMinutes).Date);

            // East of UTC the first day begins before the range.
            return FromUnixMicroseconds(Math.Max(ClockToUtc(midnight, shownZone), MinMicroseconds));
        }

        /// <summary>
        /// All parts at once, in local time or another zone: <c>year</c>, <c>month</c>, <c>day</c>, <c>weekday</c>,
        /// <c>hour</c>, <c>minute</c>, <c>second</c>, <c>millisecond</c> and <c>microsecond</c>.
        /// The methods of <see cref="Time"/> take this dictionary.
        /// An empty date gives an empty dictionary, an offset that no zone has too, but with an error.
        /// </summary>
        /// <param name="offsetMinutes">
        /// The distance to UTC, -840 to 840 in steps of 15: <see cref="Utc"/>, 60 for +01:00
        /// or <see cref="LocalTime"/>.
        /// </param>
        /// <returns>The parts by name.</returns>
        public readonly Collections.Dictionary ToDictionary(long offsetMinutes = LocalTime)
        {
            var parts = new Collections.Dictionary();

            if (!IsOffset(offsetMinutes))
            {
                GD.PushError($"Cannot read a DateTime with an offset of {offsetMinutes} minutes, no time zone has it. The dictionary is empty.");
                return parts;
            }

            if (IsSet)
            {
                System.DateTime clock = ToClock(offsetMinutes);
                parts["year"] = clock.Year;
                parts["month"] = clock.Month;
                parts["day"] = clock.Day;
                parts["weekday"] = (int)clock.DayOfWeek;
                parts["hour"] = clock.Hour;
                parts["minute"] = clock.Minute;
                parts["second"] = clock.Second;
                parts["millisecond"] = clock.Millisecond;
                parts["microsecond"] = clock.Microsecond;
            }

            return parts;
        }

        /// <summary>
        /// Changes the day of this date itself in one step, the clock time stays: 18:30 on 24 December and
        /// <c>ChangeDate(2027, 3, 31)</c> give 18:30 on 31 March 2027. An empty date becomes that day at 00:00.
        /// Invalid input such as 30 February or an offset that no zone has changes nothing, with an error.
        /// </summary>
        /// <remarks>On a property, such as <c>chest.OpensAt</c>, this changes only a copy. Use a variable there.</remarks>
        /// <param name="year">The year, 1 to 9999.</param>
        /// <param name="month">The month, 1 to 12.</param>
        /// <param name="day">The day of the month, from 1.</param>
        /// <param name="offsetMinutes">The zone whose clock time stays, as in <see cref="FromParts"/>.</param>
        public void ChangeDate(long year, long month, long day, long offsetMinutes = LocalTime)
        {
            if (!IsDay(year, month, day))
            {
                GD.PushError($"Cannot change a DateTime to year {year}, month {month}, day {day}. It is unchanged.");
                return;
            }

            if (!IsOffset(offsetMinutes))
            {
                GD.PushError($"Cannot change a DateTime with an offset of {offsetMinutes} minutes, no time zone has it. It is unchanged.");
                return;
            }

            if (IsSet)
            {
                MoveToDay(year, month, day, offsetMinutes);
            }
            else
            {
                this = FromUnixMicroseconds(ClockToUtc(DayToClock(year, month, day), offsetMinutes));
            }
        }

        /// <summary>
        /// Adds years to this date itself, only positive numbers. 29 February gives 28 February if the year has none.
        /// The clock time stays the same, also when the clocks change. A negative number, an offset that no zone has
        /// or an empty date changes nothing, a result out of range stays at the latest date, all with an error.
        /// </summary>
        /// <remarks>On a property, such as <c>chest.OpensAt</c>, this changes only a copy. Use a variable there.</remarks>
        /// <param name="years">The number of years, 0 or more.</param>
        /// <param name="offsetMinutes">The zone whose clock time stays, as in <see cref="FromParts"/>.</param>
        public void AddYears(long years, long offsetMinutes = LocalTime) => MoveMonths(years, 12, offsetMinutes);

        /// <summary>
        /// Adds months to this date itself, only positive numbers. If the month is too short, the last day counts.
        /// The clock time stays the same, also when the clocks change. A negative number, an offset that no zone has
        /// or an empty date changes nothing, a result out of range stays at the latest date, all with an error.
        /// </summary>
        /// <remarks>On a property, such as <c>chest.OpensAt</c>, this changes only a copy. Use a variable there.</remarks>
        /// <param name="months">The number of months, 0 or more.</param>
        /// <param name="offsetMinutes">The zone whose clock time stays, as in <see cref="FromParts"/>.</param>
        public void AddMonths(long months, long offsetMinutes = LocalTime) => MoveMonths(months, 1, offsetMinutes);

        /// <summary>
        /// Adds days to this date itself, only positive numbers. For exactly 24 hours, use <see cref="AddHours"/>.
        /// The clock time stays the same, also when the clocks change. A negative number, an offset that no zone has
        /// or an empty date changes nothing, a result out of range stays at the latest date, all with an error.
        /// </summary>
        /// <remarks>On a property, such as <c>chest.OpensAt</c>, this changes only a copy. Use a variable there.</remarks>
        /// <param name="days">The number of days, 0 or more.</param>
        /// <param name="offsetMinutes">The zone whose clock time stays, as in <see cref="FromParts"/>.</param>
        public void AddDays(long days, long offsetMinutes = LocalTime) => MoveDays(days, 1, offsetMinutes);

        /// <summary>
        /// Adds hours to this date itself, only positive numbers. 18:30 plus 2 hours is 20:30.
        /// Errors: a negative number, <see cref="double.NaN"/> or an empty date changes nothing, a result out of range stays at the latest date.
        /// </summary>
        /// <remarks>On a property, such as <c>chest.OpensAt</c>, this changes only a copy. Use <c>+=</c> there.</remarks>
        /// <param name="hours">The number of hours, 0 or more.</param>
        public void AddHours(double hours) => MoveExact(hours, MicrosecondsPerHour);

        /// <summary>
        /// Adds minutes to this date itself, only positive numbers. 18:30 plus 45 minutes is 19:15.
        /// Errors: a negative number, <see cref="double.NaN"/> or an empty date changes nothing, a result out of range stays at the latest date.
        /// </summary>
        /// <remarks>On a property, such as <c>chest.OpensAt</c>, this changes only a copy. Use <c>+=</c> there.</remarks>
        /// <param name="minutes">The number of minutes, 0 or more.</param>
        public void AddMinutes(double minutes) => MoveExact(minutes, MicrosecondsPerMinute);

        /// <summary>
        /// Adds seconds to this date itself, only positive numbers. 18:30:00 plus 30 seconds is 18:30:30.
        /// Errors: a negative number, <see cref="double.NaN"/> or an empty date changes nothing, a result out of range stays at the latest date.
        /// </summary>
        /// <remarks>On a property, such as <c>chest.OpensAt</c>, this changes only a copy. Use <c>+=</c> there.</remarks>
        /// <param name="seconds">The number of seconds, 0 or more.</param>
        public void AddSeconds(double seconds) => MoveExact(seconds, MicrosecondsPerSecond);

        /// <summary>
        /// Adds milliseconds to this date itself, only positive numbers. 2.4 is 2.4 ms later.
        /// Errors: a negative number, <see cref="double.NaN"/> or an empty date changes nothing, a result out of range stays at the latest date.
        /// </summary>
        /// <remarks>On a property, such as <c>chest.OpensAt</c>, this changes only a copy. Use <c>+=</c> there.</remarks>
        /// <param name="milliseconds">The number of milliseconds, 0 or more.</param>
        public void AddMilliseconds(double milliseconds) => MoveExact(milliseconds, MicrosecondsPerMillisecond);

        /// <summary>
        /// Adds microseconds to this date itself, only positive numbers. 400 is 400 microseconds later.
        /// Errors: a negative number or an empty date changes nothing, a result out of range stays at the latest date.
        /// </summary>
        /// <remarks>On a property, such as <c>chest.OpensAt</c>, this changes only a copy. Use <c>+=</c> there.</remarks>
        /// <param name="microseconds">The number of microseconds, 0 or more.</param>
        public void AddMicroseconds(long microseconds) => MoveExact(microseconds, 1);

        /// <summary>
        /// Subtracts years from this date itself, only positive numbers. 29 February gives 28 February if the year has none.
        /// The clock time stays the same, also when the clocks change. A negative number, an offset that no zone has
        /// or an empty date changes nothing, a result out of range stays at the earliest date, all with an error.
        /// </summary>
        /// <remarks>On a property, such as <c>chest.OpensAt</c>, this changes only a copy. Use a variable there.</remarks>
        /// <param name="years">The number of years, 0 or more.</param>
        /// <param name="offsetMinutes">The zone whose clock time stays, as in <see cref="FromParts"/>.</param>
        public void SubtractYears(long years, long offsetMinutes = LocalTime) => MoveMonths(years, -12, offsetMinutes);

        /// <summary>
        /// Subtracts months from this date itself, only positive numbers. If the month is too short, the last day counts.
        /// The clock time stays the same, also when the clocks change. A negative number, an offset that no zone has
        /// or an empty date changes nothing, a result out of range stays at the earliest date, all with an error.
        /// </summary>
        /// <remarks>On a property, such as <c>chest.OpensAt</c>, this changes only a copy. Use a variable there.</remarks>
        /// <param name="months">The number of months, 0 or more.</param>
        /// <param name="offsetMinutes">The zone whose clock time stays, as in <see cref="FromParts"/>.</param>
        public void SubtractMonths(long months, long offsetMinutes = LocalTime) => MoveMonths(months, -1, offsetMinutes);

        /// <summary>
        /// Subtracts days from this date itself, only positive numbers. For exactly 24 hours, use <see cref="SubtractHours"/>.
        /// The clock time stays the same, also when the clocks change. A negative number, an offset that no zone has
        /// or an empty date changes nothing, a result out of range stays at the earliest date, all with an error.
        /// </summary>
        /// <remarks>On a property, such as <c>chest.OpensAt</c>, this changes only a copy. Use a variable there.</remarks>
        /// <param name="days">The number of days, 0 or more.</param>
        /// <param name="offsetMinutes">The zone whose clock time stays, as in <see cref="FromParts"/>.</param>
        public void SubtractDays(long days, long offsetMinutes = LocalTime) => MoveDays(days, -1, offsetMinutes);

        /// <summary>
        /// Subtracts hours from this date itself, only positive numbers. 18:30 minus 2 hours is 16:30.
        /// Errors: a negative number, <see cref="double.NaN"/> or an empty date changes nothing, a result out of range stays at the earliest date.
        /// </summary>
        /// <remarks>On a property, such as <c>chest.OpensAt</c>, this changes only a copy. Use <c>-=</c> there.</remarks>
        /// <param name="hours">The number of hours, 0 or more.</param>
        public void SubtractHours(double hours) => MoveExact(hours, -MicrosecondsPerHour);

        /// <summary>
        /// Subtracts minutes from this date itself, only positive numbers. 18:30 minus 45 minutes is 17:45.
        /// Errors: a negative number, <see cref="double.NaN"/> or an empty date changes nothing, a result out of range stays at the earliest date.
        /// </summary>
        /// <remarks>On a property, such as <c>chest.OpensAt</c>, this changes only a copy. Use <c>-=</c> there.</remarks>
        /// <param name="minutes">The number of minutes, 0 or more.</param>
        public void SubtractMinutes(double minutes) => MoveExact(minutes, -MicrosecondsPerMinute);

        /// <summary>
        /// Subtracts seconds from this date itself, only positive numbers. 18:30:30 minus 30 seconds is 18:30:00.
        /// Errors: a negative number, <see cref="double.NaN"/> or an empty date changes nothing, a result out of range stays at the earliest date.
        /// </summary>
        /// <remarks>On a property, such as <c>chest.OpensAt</c>, this changes only a copy. Use <c>-=</c> there.</remarks>
        /// <param name="seconds">The number of seconds, 0 or more.</param>
        public void SubtractSeconds(double seconds) => MoveExact(seconds, -MicrosecondsPerSecond);

        /// <summary>
        /// Subtracts milliseconds from this date itself, only positive numbers. 2.4 is 2.4 ms earlier.
        /// Errors: a negative number, <see cref="double.NaN"/> or an empty date changes nothing, a result out of range stays at the earliest date.
        /// </summary>
        /// <remarks>On a property, such as <c>chest.OpensAt</c>, this changes only a copy. Use <c>-=</c> there.</remarks>
        /// <param name="milliseconds">The number of milliseconds, 0 or more.</param>
        public void SubtractMilliseconds(double milliseconds) => MoveExact(milliseconds, -MicrosecondsPerMillisecond);

        /// <summary>
        /// Subtracts microseconds from this date itself, only positive numbers. 400 is 400 microseconds earlier.
        /// Errors: a negative number or an empty date changes nothing, a result out of range stays at the earliest date.
        /// </summary>
        /// <remarks>On a property, such as <c>chest.OpensAt</c>, this changes only a copy. Use <c>-=</c> there.</remarks>
        /// <param name="microseconds">The number of microseconds, 0 or more.</param>
        public void SubtractMicroseconds(long microseconds) => MoveExact(microseconds, -1);

        private readonly bool CanSet(string part, long value, long min, long max)
        {
            if (!IsSet)
            {
                GD.PushError($"Cannot set the {part} of an empty DateTime, it stays empty. Use ChangeDate() first.");
                return false;
            }

            if (value < min || value > max)
            {
                GD.PushError($"Cannot set the {part} of this DateTime to {value}, only {min} to {max} are possible. It is unchanged.");
                return false;
            }

            return true;
        }

        private void SetDatePart(string part, long value, long max, long year, long month, long day)
        {
            if (CanSet(part, value, 1, max))
            {
                MoveToDay(year, month, day, LocalTime);
            }
        }

        // `count` is how many of this part the next larger one has.
        private void SetTimePart(string part, long value, long count, long unit)
        {
            if (CanSet(part, value, 0, count - 1))
            {
                long clock = ToMicroseconds(ToClock(LocalTime));
                long oldValue = (clock - MinMicroseconds) / unit % count;
                MoveToClock(clock + ((value - oldValue) * unit), LocalTime);
            }
        }

        private readonly bool CanMove(double value, long offsetMinutes = Utc)
        {
            if (!IsSet)
            {
                GD.PushError("Cannot add to an empty DateTime or subtract from it, it stays empty.");
                return false;
            }

            if (double.IsNaN(value) || value < 0)
            {
                GD.PushError("Only a positive number can be added to a DateTime or subtracted from it, it is unchanged.");
                return false;
            }

            if (!IsOffset(offsetMinutes))
            {
                GD.PushError($"Cannot change a DateTime with an offset of {offsetMinutes} minutes, no time zone has it. It is unchanged.");
                return false;
            }

            return true;
        }

        // Half a microsecond is rounded away from zero, as in C++.
        private void MoveExact(double value, long unit)
        {
            if (CanMove(value))
            {
                double step = Math.Round(value * unit, MidpointRounding.AwayFromZero);
                _unixMicroseconds = Limit(_unixMicroseconds + (long)Math.Clamp(step, -MaxStep, MaxStep));
            }
        }

        private void MoveExact(long microseconds, int sign)
        {
            if (CanMove(microseconds))
            {
                MoveSpan(microseconds, sign);
            }
        }

        // A duration can be negative too.
        private void MoveSpan(long microseconds, int sign)
        {
            if (CanMove(0))
            {
                _unixMicroseconds = Limit(_unixMicroseconds + (Math.Clamp(microseconds, -MaxStep, MaxStep) * sign));
            }
        }

        private void MoveDays(long days, int sign, long offsetMinutes)
        {
            if (CanMove(days, offsetMinutes))
            {
                long step = Math.Min(days, MaxDays) * MicrosecondsPerDay * sign;
                MoveToClock(ToMicroseconds(ToClock(offsetMinutes)) + step, offsetMinutes);
            }
        }

        // `unit` is 1 for months and 12 for years, negative to go back.
        private void MoveMonths(long count, int unit, long offsetMinutes)
        {
            if (!CanMove(count, offsetMinutes))
            {
                return;
            }

            System.DateTime clock = ToClock(offsetMinutes);
            long month = ((clock.Year - 1) * 12) + clock.Month - 1 + (Math.Min(count, 120000) * unit);
            if (month is >= 0 and < 9999 * 12)
            {
                MoveToDay((month / 12) + 1, (month % 12) + 1, clock.Day, offsetMinutes);
            }
            else
            {
                MoveToClock(Math.Sign(unit) * MaxStep, offsetMinutes);
            }
        }

        // The clock time stays. If the month is too short, its last day counts.
        private void MoveToDay(long year, long month, long day, long offsetMinutes)
        {
            long timeOfDay = ToClock(offsetMinutes).TimeOfDay.Ticks / System.TimeSpan.TicksPerMicrosecond;
            MoveToClock(DayToClock(year, month, day) + timeOfDay, offsetMinutes);
        }

        private static long DayToClock(long year, long month, long day)
        {
            int lastDay = System.DateTime.DaysInMonth((int)year, (int)month);
            return ToMicroseconds(new System.DateTime((int)year, (int)month, Math.Min((int)day, lastDay)));
        }

        // Moves this date to another time on the clock it shows. A time out of range gives the end of the range.
        private void MoveToClock(long clock, long offsetMinutes)
        {
            long offset = ToOffset(_unixMicroseconds, offsetMinutes);
            long moment = IsInRange(clock) ? ClockToUtc(clock, offsetMinutes) : clock;

            // On the same day the second of two equal clock times stays in its half, and an end of the range
            // stays in UTC, as long as the new time has that offset too.
            long oldClock = _unixMicroseconds + (offset * MicrosecondsPerMinute);
            bool sameDay = (oldClock - MinMicroseconds) / MicrosecondsPerDay == (clock - MinMicroseconds) / MicrosecondsPerDay;
            if (sameDay && ClockToUtc(oldClock, offsetMinutes) != _unixMicroseconds)
            {
                long sameOffset = clock - (offset * MicrosecondsPerMinute);
                if (IsInRange(sameOffset) && ToOffset(sameOffset, offsetMinutes) == offset)
                {
                    moment = sameOffset;
                }
            }

            _unixMicroseconds = Limit(moment);
        }

        /// <summary>
        /// Creates a date from ISO 8601 text, as <see cref="ToString()"/> gives it: <c>2026-12-24T18:30:00+01:00</c>,
        /// <c>2026-12-24T17:30:00Z</c>, <c>2026-12-24 18:30:00.5</c>, <c>2026-12-24T18:30</c> or <c>2026-12-24</c>.
        /// An empty text gives an empty date. Digits after the sixth one of a second are cut off.
        /// Invalid input such as <c>24.12.2026</c> or <c>2026-02-30</c> gives an empty date, a moment out of range
        /// the earliest or latest one, both with an error, never an exception.
        /// </summary>
        /// <param name="text">The text to read.</param>
        /// <param name="offsetMinutes">The zone of a text without an offset, as in <see cref="FromParts"/>.</param>
        /// <returns>The date, or an empty one.</returns>
        public static DateTime Parse(string text, long offsetMinutes = LocalTime)
        {
            if (!IsOffset(offsetMinutes))
            {
                GD.PushError($"Cannot read a DateTime with an offset of {offsetMinutes} minutes, no time zone has it. The date is empty.");
                return default;
            }

            ReadOnlySpan<char> rest = StripEdges(text);
            if (rest.IsEmpty)
            {
                return default;
            }

            if (!TryRead(rest, ref offsetMinutes, out long clock))
            {
                GD.PushError($"Cannot read \"{text}\" as a DateTime, it is empty. The form is year-month-day[Thours:minutes[:seconds[.fraction]][Z or +hours:minutes]].");
                return default;
            }

            return FromUnixMicroseconds(ClockToUtc(clock, offsetMinutes));
        }

        // `Trim()` also cuts other spaces, such as the no-break space. C++ does not.
        private static ReadOnlySpan<char> StripEdges(ReadOnlySpan<char> text)
        {
            while (text.Length > 0 && text[0] <= ' ')
            {
                text = text[1..];
            }

            while (text.Length > 0 && text[^1] <= ' ')
            {
                text = text[..^1];
            }

            return text;
        }

        // Reads a date, its time and its offset. Without an offset in the text, `offsetMinutes` stays.
        private static bool TryRead(ReadOnlySpan<char> text, ref long offsetMinutes, out long clock)
        {
            clock = 0;
            if (!ReadNumber(ref text, 4, 9999, out long year)
                || !ReadCharacter(ref text, '-') || !ReadNumber(ref text, 2, 12, out long month)
                || !ReadCharacter(ref text, '-') || !ReadNumber(ref text, 2, 31, out long day)
                || !IsDay(year, month, day))
            {
                return false;
            }

            clock = DayToClock(year, month, day);
            if (text.IsEmpty)
            {
                return true;
            }

            if ((!ReadCharacter(ref text, 'T') && !ReadCharacter(ref text, ' '))
                || !ReadNumber(ref text, 2, 23, out long hour)
                || !ReadCharacter(ref text, ':') || !ReadNumber(ref text, 2, 59, out long minute))
            {
                return false;
            }

            clock += (hour * MicrosecondsPerHour) + (minute * MicrosecondsPerMinute);
            if (ReadCharacter(ref text, ':'))
            {
                if (!ReadNumber(ref text, 2, 59, out long second))
                {
                    return false;
                }

                clock += second * MicrosecondsPerSecond;
                if (ReadCharacter(ref text, '.') && !ReadFraction(ref text, ref clock))
                {
                    return false;
                }
            }

            if (ReadCharacter(ref text, 'Z'))
            {
                offsetMinutes = Utc;
            }
            else if (!text.IsEmpty)
            {
                // Any minute counts: very old dates have offsets such as +00:53, and `ToString()` writes them.
                bool negative = ReadCharacter(ref text, '-');
                if ((!negative && !ReadCharacter(ref text, '+')) || !ReadNumber(ref text, 2, 23, out hour)
                    || !ReadCharacter(ref text, ':') || !ReadNumber(ref text, 2, 59, out minute))
                {
                    return false;
                }

                offsetMinutes = ((hour * 60) + minute) * (negative ? -1 : 1);
            }

            return text.IsEmpty;
        }

        // Digits after the sixth one are cut off.
        private static bool ReadFraction(ref ReadOnlySpan<char> text, ref long clock)
        {
            int count = 0;
            for (long unit = MicrosecondsPerSecond / 10; count < text.Length && char.IsAsciiDigit(text[count]); unit /= 10)
            {
                clock += (text[count] - '0') * unit;
                count++;
            }

            text = text[count..];
            return count > 0;
        }

        // Reads a number with exactly that many digits.
        private static bool ReadNumber(ref ReadOnlySpan<char> text, int digits, long max, out long number)
        {
            number = 0;
            for (int i = 0; i < digits; i++)
            {
                if (i >= text.Length || !char.IsAsciiDigit(text[i]))
                {
                    return false;
                }

                number = (number * 10) + (text[i] - '0');
            }

            text = text[digits..];
            return number <= max;
        }

        private static bool ReadCharacter(ref ReadOnlySpan<char> text, char character)
        {
            if (text.IsEmpty || text[0] != character)
            {
                return false;
            }

            text = text[1..];
            return true;
        }

        private static bool IsMonth(long year, long month) => year is >= 1 and <= 9999 && month is >= 1 and <= 12;

        private static bool IsDay(long year, long month, long day)
        {
            return IsMonth(year, month) && day >= 1 && day <= System.DateTime.DaysInMonth((int)year, (int)month);
        }

        private static bool IsOffset(long offsetMinutes)
        {
            return offsetMinutes == LocalTime
                || (offsetMinutes is >= -MaxOffsetMinutes and <= MaxOffsetMinutes && offsetMinutes % OffsetStep == 0);
        }

        private static bool IsInRange(long microseconds) => microseconds is >= MinMicroseconds and <= MaxMicroseconds;

        private static long Limit(long microseconds)
        {
            if (microseconds > MaxMicroseconds)
            {
                GD.PushError("The DateTime is too late, it stays at the latest date.");
                return MaxMicroseconds;
            }

            if (microseconds < MinMicroseconds)
            {
                GD.PushError("The DateTime is too early, it stays at the earliest date.");
                return MinMicroseconds;
            }

            return microseconds;
        }

        // .NET counts in ticks of 100 ns since year 1, a rest is cut off.
        private static long ToMicroseconds(System.DateTime value)
        {
            return (value.Ticks / System.TimeSpan.TicksPerMicrosecond) + MinMicroseconds;
        }

        private static System.DateTime ToNet(long microseconds, DateTimeKind kind)
        {
            return new System.DateTime((microseconds - MinMicroseconds) * System.TimeSpan.TicksPerMicrosecond, kind);
        }

        // The offset the device has at that moment in UTC, in whole minutes. Outside the range the one of its end counts.
        private static long LocalOffsetAt(long microseconds)
        {
            System.DateTime moment = ToNet(Math.Clamp(microseconds, MinMicroseconds, MaxMicroseconds), DateTimeKind.Utc);
            return TimeZoneInfo.Local.GetUtcOffset(moment).Ticks / System.TimeSpan.TicksPerMinute;
        }

        private static long OffsetAt(long microseconds, long offsetMinutes)
        {
            return offsetMinutes == LocalTime ? LocalOffsetAt(microseconds) : offsetMinutes;
        }

        // The zone a moment is shown in. If its clock time would leave the range, that is UTC.
        private static long ToShownZone(long microseconds, long offsetMinutes)
        {
            long clock = microseconds + (OffsetAt(microseconds, offsetMinutes) * MicrosecondsPerMinute);
            return IsInRange(clock) ? offsetMinutes : Utc;
        }

        private static long ToOffset(long microseconds, long offsetMinutes) => OffsetAt(microseconds, ToShownZone(microseconds, offsetMinutes));

        // What calendar and clock show in a zone. Only for a date that is not empty.
        private readonly System.DateTime ToClock(long offsetMinutes)
        {
            return ToNet(_unixMicroseconds + (ToOffset(_unixMicroseconds, offsetMinutes) * MicrosecondsPerMinute), DateTimeKind.Unspecified);
        }

        // The way back: the moment in UTC when the clock of a zone shows this time. It can be out of range.
        private static long ClockToUtc(long clock, long offsetMinutes)
        {
            if (offsetMinutes != LocalTime)
            {
                return clock - (offsetMinutes * MicrosecondsPerMinute);
            }

            // One day away is before and after a change of the clocks, in every zone.
            long before = LocalOffsetAt(clock - MicrosecondsPerDay);
            long after = LocalOffsetAt(clock + MicrosecondsPerDay);
            long early = clock - (Math.Max(before, after) * MicrosecondsPerMinute);
            long late = clock - (Math.Min(before, after) * MicrosecondsPerMinute);

            // A time that comes twice means the first one.
            if (early + (LocalOffsetAt(early) * MicrosecondsPerMinute) == clock)
            {
                return early;
            }

            // If the clocks skip this time, the offset before the change moves it on. That is the smaller one.
            return late;
        }

        /// <summary>
        /// Converts a <see cref="System.DateTime"/> of .NET to a <see cref="DateTime"/>.
        /// <see cref="DateTimeKind.Utc"/> stays, <see cref="DateTimeKind.Local"/> and
        /// <see cref="DateTimeKind.Unspecified"/> count as local time, as in
        /// <see cref="System.DateTime.ToUniversalTime"/>. For an unspecified time that comes twice, .NET takes the second one.
        /// .NET counts in 100 ns, a rest below 1 microsecond is cut off.
        /// <c>default(System.DateTime)</c> gives an empty date.
        /// To compare both types, convert one side first.
        /// </summary>
        /// <param name="value">The date of .NET.</param>
        public static implicit operator DateTime(System.DateTime value)
        {
            // The earliest date has the same ticks as `default`, but it is in UTC.
            if (value.Ticks == 0 && value.Kind == DateTimeKind.Unspecified)
            {
                return default;
            }

            return FromUnixMicroseconds(ToMicroseconds(value.ToUniversalTime()));
        }

        /// <summary>
        /// Converts a <see cref="DateTime"/> to a <see cref="System.DateTime"/> of .NET, always in UTC.
        /// An empty date gives <c>default(System.DateTime)</c>.
        /// To compare both types, convert one side first.
        /// </summary>
        /// <param name="value">The date to convert.</param>
        public static implicit operator System.DateTime(DateTime value)
        {
            return value.IsSet ? ToNet(value._unixMicroseconds, DateTimeKind.Utc) : default;
        }

        /// <summary>
        /// That much later, exact: 24 hours are 24 hours, also when the clocks change.
        /// A result out of range stays at the latest or earliest date, an empty date stays empty, both with an error.
        /// </summary>
        /// <param name="left">The date.</param>
        /// <param name="right">The duration to add.</param>
        /// <returns>The later date.</returns>
        public static DateTime operator +(DateTime left, TimeSpan right)
        {
            left.MoveSpan(right.TotalMicroseconds, 1);
            return left;
        }

        /// <summary>
        /// That much earlier, exact: 24 hours are 24 hours, also when the clocks change.
        /// A result out of range stays at the earliest or latest date, an empty date stays empty, both with an error.
        /// </summary>
        /// <param name="left">The date.</param>
        /// <param name="right">The duration to subtract.</param>
        /// <returns>The earlier date.</returns>
        public static DateTime operator -(DateTime left, TimeSpan right)
        {
            left.MoveSpan(right.TotalMicroseconds, -1);
            return left;
        }

        /// <summary>
        /// The duration between two dates, negative if the left one is earlier.
        /// If one of them is empty, a duration of zero, with an error.
        /// </summary>
        /// <param name="left">The left date.</param>
        /// <param name="right">The right date.</param>
        /// <returns>The duration from the right date to the left one.</returns>
        public static TimeSpan operator -(DateTime left, DateTime right)
        {
            if (!left.IsSet || !right.IsSet)
            {
                GD.PushError("There is no duration between two DateTimes if one of them is empty, it is zero.");
                return default;
            }

            return TimeSpan.FromMicroseconds(left._unixMicroseconds - right._unixMicroseconds);
        }

        /// <summary>
        /// Returns <see langword="true"/> if both are the same moment, or both are empty.
        /// </summary>
        /// <param name="left">The left date.</param>
        /// <param name="right">The right date.</param>
        /// <returns>Whether or not the dates are equal.</returns>
        public static bool operator ==(DateTime left, DateTime right)
        {
            return left.Equals(right);
        }

        /// <summary>
        /// Returns <see langword="true"/> if the moments differ, or only one is empty.
        /// </summary>
        /// <param name="left">The left date.</param>
        /// <param name="right">The right date.</param>
        /// <returns>Whether or not the dates are different.</returns>
        public static bool operator !=(DateTime left, DateTime right)
        {
            return !left.Equals(right);
        }

        /// <summary>
        /// Returns <see langword="true"/> if the left date is earlier. An empty date is earlier than every other date.
        /// </summary>
        /// <param name="left">The left date.</param>
        /// <param name="right">The right date.</param>
        /// <returns>Whether or not the left date is earlier.</returns>
        public static bool operator <(DateTime left, DateTime right)
        {
            return left.CompareTo(right) < 0;
        }

        /// <summary>
        /// Returns <see langword="true"/> if the left date is earlier or the same.
        /// </summary>
        /// <param name="left">The left date.</param>
        /// <param name="right">The right date.</param>
        /// <returns>Whether or not the left date is earlier or the same.</returns>
        public static bool operator <=(DateTime left, DateTime right)
        {
            return left.CompareTo(right) <= 0;
        }

        /// <summary>
        /// Returns <see langword="true"/> if the left date is later.
        /// </summary>
        /// <param name="left">The left date.</param>
        /// <param name="right">The right date.</param>
        /// <returns>Whether or not the left date is later.</returns>
        public static bool operator >(DateTime left, DateTime right)
        {
            return left.CompareTo(right) > 0;
        }

        /// <summary>
        /// Returns <see langword="true"/> if the left date is later or the same.
        /// </summary>
        /// <param name="left">The left date.</param>
        /// <param name="right">The right date.</param>
        /// <returns>Whether or not the left date is later or the same.</returns>
        public static bool operator >=(DateTime left, DateTime right)
        {
            return left.CompareTo(right) >= 0;
        }

        /// <summary>
        /// Compares this date with another one, for example to sort an array.
        /// An empty date comes before every other date.
        /// </summary>
        /// <param name="other">The other date.</param>
        /// <returns>A negative number if this date is earlier, 0 if both are equal, else a positive number.</returns>
        public readonly int CompareTo(DateTime other)
        {
            return IsSet == other.IsSet
                ? _unixMicroseconds.CompareTo(other._unixMicroseconds)
                : IsSet.CompareTo(other.IsSet);
        }

        /// <summary>
        /// Returns <see langword="true"/> if <paramref name="obj"/> is a <see cref="DateTime"/> with the same moment,
        /// or both are empty. A <see cref="System.DateTime"/> as an object is never equal.
        /// </summary>
        /// <param name="obj">The object to compare with.</param>
        /// <returns>Whether or not the date and the object are equal.</returns>
        public override readonly bool Equals([NotNullWhen(true)] object? obj)
        {
            return obj is DateTime other && Equals(other);
        }

        /// <summary>
        /// Returns <see langword="true"/> if both are the same moment, or both are empty.
        /// </summary>
        /// <param name="other">The other date.</param>
        /// <returns>Whether or not the dates are equal.</returns>
        public readonly bool Equals(DateTime other)
        {
            return IsSet == other.IsSet && _unixMicroseconds == other._unixMicroseconds;
        }

        /// <summary>
        /// Serves as the hash function for <see cref="DateTime"/>.
        /// </summary>
        /// <returns>A hash code for this date.</returns>
        public override readonly int GetHashCode()
        {
            return HashCode.Combine(_unixMicroseconds, IsSet);
        }

        /// <summary>
        /// Converts this date to the fixed text, ISO 8601 in local time with its offset:
        /// <c>2026-12-24T18:30:00+01:00</c>. Fractions of a second only when there are some. An empty date gives an empty text.
        /// <see cref="Parse"/> reads it back on every device.
        /// </summary>
        /// <returns>The text of this date.</returns>
        public override readonly string ToString() => ToString(LocalTime);

        /// <summary>
        /// Converts this date to the fixed text in any zone. With <see cref="Utc"/>: <c>2026-12-24T17:30:00Z</c>.
        /// An empty date gives an empty text. An offset that no zone has gives local time, with an error.
        /// </summary>
        /// <param name="offsetMinutes">The zone to show, as in <see cref="FromParts"/>.</param>
        /// <returns>The text of this date.</returns>
        public readonly string ToString(long offsetMinutes)
        {
            if (!IsOffset(offsetMinutes))
            {
                GD.PushError($"Cannot show a DateTime with an offset of {offsetMinutes} minutes, no time zone has it. The text is in local time.");
                offsetMinutes = LocalTime;
            }

            if (!IsSet)
            {
                return "";
            }

            System.DateTime clock = ToClock(offsetMinutes);
            long fraction = ToFraction(clock);

            // Local time that is 0 minutes away from UTC is still local time: +00:00.
            bool isUtc = ToShownZone(_unixMicroseconds, offsetMinutes) == Utc;
            string zone = isUtc ? "Z" : OffsetText(ToOffset(_unixMicroseconds, offsetMinutes));
            string text = string.Create(CultureInfo.InvariantCulture, $"{clock.Year:D4}-{clock.Month:D2}-{clock.Day:D2}T{clock.Hour:D2}:{clock.Minute:D2}:{clock.Second:D2}");
            return text + (fraction > 0 ? "." + Digits(fraction, 6) : "") + zone;
        }

        /// <summary>
        /// Converts this date to text in your own <paramref name="format"/>, with the letters of C#:
        /// <c>d MMMM yyyy, HH:mm</c> gives <c>24 December 2026, 18:30</c>. An empty date gives an empty text.
        /// A wrong format, such as <c>HH:xx</c> or an open quote, gives an error and the fixed text of
        /// <see cref="ToString(long)"/> in the same zone. An offset that no zone has gives an error and the fixed text
        /// in local time. Never an exception.
        /// </summary>
        /// <remarks>
        /// The letters are <c>yyyy</c>, <c>yy</c>, <c>M</c> to <c>MMMM</c>, <c>d</c> to <c>dddd</c>, <c>H</c>, <c>h</c>,
        /// <c>m</c> and <c>s</c>, also twice, <c>tt</c>, <c>f</c> to <c>ffffff</c> and <c>zzz</c>.
        /// Text in single or double quotes and a character after a backslash stay as they are. Nothing is rounded.
        /// Names and AM/PM go through the translations of the game, the keys are the English words.
        /// Unlike in <see cref="System.DateTime"/>, a single letter such as <c>d</c> is the day, not a whole format.
        /// <see langword="null"/> and an empty format give the fixed text.
        /// Call this method directly: <c>$"{date:HH}"</c> ignores the format and shows the fixed text.
        /// </remarks>
        /// <param name="format">The format of the text.</param>
        /// <param name="offsetMinutes">The zone to show, as in <see cref="FromParts"/>.</param>
        /// <returns>The text of this date.</returns>
        public readonly string ToString(string? format, long offsetMinutes = LocalTime)
        {
            // The fixed text shows the error of a wrong offset.
            if (!IsSet || !IsOffset(offsetMinutes) || string.IsNullOrEmpty(format))
            {
                return ToString(offsetMinutes);
            }

            System.DateTime clock = ToClock(offsetMinutes);
            var text = new StringBuilder();
            int position = 0;
            while (position < format.Length)
            {
                char character = format[position];

                if (character is '\'' or '"')
                {
                    int end = format.IndexOf(character, position + 1);
                    if (end < 0)
                    {
                        GD.PushError($"The DateTime format \"{format}\" has an open quote, the fixed text is used.");
                        return ToString(offsetMinutes);
                    }

                    text.Append(format, position + 1, end - position - 1);
                    position = end + 1;
                    continue;
                }

                if (character == '\\' && position + 1 < format.Length)
                {
                    // The second half of a pair is no letter and follows on its own.
                    text.Append(format[position + 1]);
                    position += 2;
                    continue;
                }

                if (!TryGetLetter(format, position, out Rune letter))
                {
                    text.Append(character);
                    position++;
                    continue;
                }

                int count = 1;
                while (position + count < format.Length && format[position + count] == character)
                {
                    count++;
                }

                string? part = FormatPart(clock, character, count, offsetMinutes);
                if (part == null)
                {
                    GD.PushError($"The DateTime format \"{format}\" has an unknown letter or a wrong number of \"{letter}\", the fixed text is used.");
                    return ToString(offsetMinutes);
                }

                text.Append(part);
                position += count;
            }

            return text.ToString();
        }

        // The text for a letter that stands there `count` times, `null` if there is none.
        private readonly string? FormatPart(System.DateTime clock, char letter, int count, long offsetMinutes)
        {
            DateTimeFormatInfo names = CultureInfo.InvariantCulture.DateTimeFormat;
            return (letter, count) switch
            {
                ('y', 4) => Digits(clock.Year, 4),
                ('y', 2) => Digits(clock.Year % 100, 2),
                ('M', 4) => Translate(names.GetMonthName(clock.Month)),
                ('M', 3) => Translate(names.GetAbbreviatedMonthName(clock.Month)),
                ('M', 1 or 2) => Digits(clock.Month, count),
                ('d', 4) => Translate(names.GetDayName(clock.DayOfWeek)),
                ('d', 3) => Translate(names.GetAbbreviatedDayName(clock.DayOfWeek)),
                ('d', 1 or 2) => Digits(clock.Day, count),
                ('H', 1 or 2) => Digits(clock.Hour, count),
                ('h', 1 or 2) => Digits(((clock.Hour + 11) % 12) + 1, count),
                ('t', 2) => Translate(clock.Hour < 12 ? "AM" : "PM"),
                ('m', 1 or 2) => Digits(clock.Minute, count),
                ('s', 1 or 2) => Digits(clock.Second, count),
                ('f', >= 1 and <= 6) => Digits(ToFraction(clock), 6)[..count],
                ('z', 3) => OffsetText(ToOffset(_unixMicroseconds, offsetMinutes)),
                _ => null,
            };
        }

        private static string Translate(string name)
        {
#pragma warning disable CS0618 // Deprecated for games, but it is the way of `tr()`.
            return TranslationServer.Translate(name).ToString();
#pragma warning restore CS0618
        }

        // The microseconds of the second.
        private static long ToFraction(System.DateTime clock)
        {
            return clock.Ticks / System.TimeSpan.TicksPerMicrosecond % MicrosecondsPerSecond;
        }

        // At least that many digits, the same in every language of the computer.
        private static string Digits(long number, int digits)
        {
            return number.ToString(CultureInfo.InvariantCulture).PadLeft(digits, '0');
        }

        private static string OffsetText(long offset)
        {
            long minutes = Math.Abs(offset);
            return (offset < 0 ? "-" : "+") + Digits(minutes / 60, 2) + ":" + Digits(minutes % 60, 2);
        }

        // Letters of every language, as in TimeSpan. Half of a surrogate pair is none.
        private static bool TryGetLetter(string format, int position, out Rune letter)
        {
            return Rune.TryGetRuneAt(format, position, out letter)
                && (Rune.IsLetter(letter) || Rune.GetUnicodeCategory(letter) == UnicodeCategory.LetterNumber);
        }
    }
}
