using System;
using System.Diagnostics;
using System.Diagnostics.CodeAnalysis;
using System.Runtime.InteropServices;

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
    [StructLayout(LayoutKind.Sequential)]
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

        private const long MicrosecondsPerSecond = 1000 * 1000;
        private const long MicrosecondsPerMinute = 60 * MicrosecondsPerSecond;
        private const long MicrosecondsPerDay = 24 * 60 * MicrosecondsPerMinute;

        // The range of years 1 to 9999, the same as in .NET.
        private const long MinMicroseconds = -62135596800000000;
        private const long MaxMicroseconds = 253402300799999999;

        private const long MaxOffsetMinutes = 14 * 60;
        private const long OffsetStep = 15;

        // The layout of `godot_date_time` in C++: an `int64_t` and a `bool`. All zeros are an empty date.
        private long _unixMicroseconds;
        private bool _isSet;

        /// <summary>
        /// The year in local time, 1 to 9999. 0 if the date is empty.
        /// </summary>
        /// <value>18:30 on 24 December 2026 gives <c>2026</c>.</value>
        public readonly long Year => _isSet ? ToClock(LocalTime).Year : 0;

        /// <summary>
        /// The month in local time, 1 to 12, as in <see cref="Time.Month"/>. 0 if the date is empty.
        /// </summary>
        /// <value>18:30 on 24 December 2026 gives <c>12</c>.</value>
        public readonly long Month => _isSet ? ToClock(LocalTime).Month : 0;

        /// <summary>
        /// The day of the month in local time, 1 to 31. 0 if the date is empty.
        /// </summary>
        /// <value>18:30 on 24 December 2026 gives <c>24</c>.</value>
        public readonly long Day => _isSet ? ToClock(LocalTime).Day : 0;

        /// <summary>
        /// The hour in local time, 0 to 23. 0 if the date is empty.
        /// </summary>
        /// <value>18:30 on 24 December 2026 gives <c>18</c>.</value>
        public readonly long Hour => _isSet ? ToClock(LocalTime).Hour : 0;

        /// <summary>
        /// The minute in local time, 0 to 59. 0 if the date is empty.
        /// </summary>
        /// <value>18:30 on 24 December 2026 gives <c>30</c>.</value>
        public readonly long Minute => _isSet ? ToClock(LocalTime).Minute : 0;

        /// <summary>
        /// The second, 0 to 59. Leap seconds do not exist here. 0 if the date is empty.
        /// </summary>
        /// <value>18:30:12 gives <c>12</c>.</value>
        public readonly long Second => _isSet ? ToClock(LocalTime).Second : 0;

        /// <summary>
        /// The milliseconds part, 0 to 999. 0 if the date is empty.
        /// </summary>
        /// <value>18:30:00.002400 gives <c>2</c>.</value>
        public readonly long Millisecond => _isSet ? ToClock(LocalTime).Millisecond : 0;

        /// <summary>
        /// The microseconds part, 0 to 999. For fractions of a second, read <see cref="Millisecond"/> first.
        /// 0 if the date is empty.
        /// </summary>
        /// <value>18:30:00.002400 gives <c>400</c>.</value>
        public readonly long Microsecond => _isSet ? ToClock(LocalTime).Microsecond : 0;

        /// <summary>
        /// The day of the week in local time, as in <see cref="Time.Weekday"/>: Sunday is 0.
        /// An empty date also gives 0, ask <see cref="IsEmpty"/> first.
        /// </summary>
        /// <value>24 December 2026 is a Thursday and gives <c>4</c>.</value>
        public readonly long Weekday => _isSet ? (long)ToClock(LocalTime).DayOfWeek : 0;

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
            date._isSet = true;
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
        public readonly bool IsEmpty() => !_isSet;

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

            if (!_isSet)
            {
                return default;
            }

            long midnight = ToMicroseconds(ToClock(offsetMinutes).Date);

            // The first day of the range starts with the range, in every zone.
            return FromUnixMicroseconds(midnight == MinMicroseconds ? MinMicroseconds : ClockToUtc(midnight, offsetMinutes));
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

            if (_isSet)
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

        // The offset this date shows in a zone. If its clock time would leave the range, it shows UTC.
        private readonly long ToOffset(long offsetMinutes)
        {
            long offset = offsetMinutes == LocalTime ? LocalOffsetAt(_unixMicroseconds) : offsetMinutes;
            return IsInRange(_unixMicroseconds + (offset * MicrosecondsPerMinute)) ? offset : Utc;
        }

        // What calendar and clock show in a zone. Only for a date that is not empty.
        private readonly System.DateTime ToClock(long offsetMinutes)
        {
            return ToNet(_unixMicroseconds + (ToOffset(offsetMinutes) * MicrosecondsPerMinute), DateTimeKind.Unspecified);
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
            return value._isSet ? ToNet(value._unixMicroseconds, DateTimeKind.Utc) : default;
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
            return _isSet == other._isSet
                ? _unixMicroseconds.CompareTo(other._unixMicroseconds)
                : _isSet.CompareTo(other._isSet);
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
            return _isSet == other._isSet && _unixMicroseconds == other._unixMicroseconds;
        }

        /// <summary>
        /// Serves as the hash function for <see cref="DateTime"/>.
        /// </summary>
        /// <returns>A hash code for this date.</returns>
        public override readonly int GetHashCode()
        {
            return HashCode.Combine(_unixMicroseconds, _isSet);
        }
    }
}
