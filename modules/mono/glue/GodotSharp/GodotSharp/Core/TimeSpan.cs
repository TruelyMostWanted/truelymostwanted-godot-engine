using System;
using System.Diagnostics;
using System.Diagnostics.CodeAnalysis;
using System.Globalization;
using System.Runtime.InteropServices;
using System.Text;

#nullable enable

namespace Godot
{
    /// <summary>
    /// One duration, such as 4 hours or 2.4 ms, positive or negative and exact to one microsecond.
    /// A result out of range stays at the largest or smallest value, about 292,000 years,
    /// and prints an error.
    /// </summary>
    [Serializable]
    [StackTraceHidden] // Errors name the line of the caller.
    [StructLayout(LayoutKind.Sequential)]
    public struct TimeSpan : IEquatable<TimeSpan>, IComparable<TimeSpan>
    {
        private const long Millisecond = 1000;
        private const long Second = 1000 * Millisecond;
        private const long Minute = 60 * Second;
        private const long Hour = 60 * Minute;
        private const long Day = 24 * Hour;

        // .NET counts in ticks of 100 ns.
        private const long MaxNetMicroseconds = long.MaxValue / System.TimeSpan.TicksPerMicrosecond;

        private const string AddError = "Only a positive number can be added to a TimeSpan, it is unchanged.";
        private const string SubtractError = "Only a positive number can be subtracted from a TimeSpan, it is unchanged.";

        // The only field: C++ reads these 8 bytes as an `int64_t`.
        private long _totalMicroseconds;

        /// <summary>
        /// The days part of the duration, negative for a negative duration.
        /// Setting it replaces only this part.
        /// </summary>
        /// <value>2 days, 3 hours and 30 minutes give <c>2</c>.</value>
        public long Days
        {
            readonly get => _totalMicroseconds / Day;
            set => SetPart(Days, value, Day);
        }

        /// <summary>
        /// The hours part of the duration, from -23 to 23, negative for a negative duration.
        /// Setting it replaces only this part, and too large a number carries over.
        /// </summary>
        /// <value>2 days, 3 hours and 30 minutes give <c>3</c>.</value>
        public long Hours
        {
            readonly get => _totalMicroseconds / Hour % 24;
            set => SetPart(Hours, value, Hour);
        }

        /// <summary>
        /// The minutes part of the duration, from -59 to 59, negative for a negative duration.
        /// Setting it replaces only this part, and too large a number carries over.
        /// </summary>
        /// <value>90 minutes give <c>30</c>.</value>
        public long Minutes
        {
            readonly get => _totalMicroseconds / Minute % 60;
            set => SetPart(Minutes, value, Minute);
        }

        /// <summary>
        /// The seconds part of the duration, from -59 to 59, negative for a negative duration.
        /// Setting it replaces only this part, and too large a number carries over.
        /// </summary>
        /// <value>90 seconds give <c>30</c>.</value>
        public long Seconds
        {
            readonly get => _totalMicroseconds / Second % 60;
            set => SetPart(Seconds, value, Second);
        }

        /// <summary>
        /// The milliseconds part of the duration, from -999 to 999, negative for a negative duration.
        /// Setting it replaces only this part, and too large a number carries over.
        /// </summary>
        /// <value>2.4 ms give <c>2</c>.</value>
        public long Milliseconds
        {
            readonly get => _totalMicroseconds / Millisecond % 1000;
            set => SetPart(Milliseconds, value, Millisecond);
        }

        /// <summary>
        /// The microseconds part of the duration, from -999 to 999, negative for a negative duration.
        /// Setting it replaces only this part, and too large a number carries over.
        /// </summary>
        /// <value>2.4 ms give <c>400</c>.</value>
        public long Microseconds
        {
            readonly get => _totalMicroseconds % 1000;
            set => SetPart(Microseconds, value, 1);
        }

        /// <summary>
        /// The whole duration in days, with fractions.
        /// </summary>
        /// <value>36 hours give <c>1.5</c>.</value>
        public readonly double TotalDays => (double)_totalMicroseconds / Day;

        /// <summary>
        /// The whole duration in hours, with fractions.
        /// </summary>
        /// <value>90 minutes give <c>1.5</c>.</value>
        public readonly double TotalHours => (double)_totalMicroseconds / Hour;

        /// <summary>
        /// The whole duration in minutes, with fractions.
        /// </summary>
        /// <value>90 minutes give <c>90.0</c>.</value>
        public readonly double TotalMinutes => (double)_totalMicroseconds / Minute;

        /// <summary>
        /// The whole duration in seconds, with fractions.
        /// </summary>
        /// <value>90 minutes give <c>5400.0</c>.</value>
        public readonly double TotalSeconds => (double)_totalMicroseconds / Second;

        /// <summary>
        /// The whole duration in milliseconds, with fractions.
        /// </summary>
        /// <value>2.4 ms give <c>2.4</c>.</value>
        public readonly double TotalMilliseconds => (double)_totalMicroseconds / Millisecond;

        /// <summary>
        /// The whole duration in microseconds. This is the stored value, so it is exact.
        /// </summary>
        /// <value>2.4 ms give <c>2400</c>.</value>
        public readonly long TotalMicroseconds => _totalMicroseconds;

        /// <summary>
        /// Constructs a copy of the given <see cref="TimeSpan"/>.
        /// </summary>
        /// <param name="from">The duration to copy.</param>
        public TimeSpan(TimeSpan from)
        {
            _totalMicroseconds = from._totalMicroseconds;
        }

        /// <summary>
        /// Constructs a <see cref="TimeSpan"/> from the sum of all units. Every number can be negative.
        /// A sum out of range stays at the largest or smallest value, <see cref="double.NaN"/> gives zero,
        /// both with an error.
        /// </summary>
        /// <param name="days">The number of days.</param>
        /// <param name="hours">The number of hours, also more than 23.</param>
        /// <param name="minutes">The number of minutes, also more than 59.</param>
        /// <param name="seconds">The number of seconds, also more than 59.</param>
        /// <param name="milliseconds">The number of milliseconds, rounded to the nearest microsecond.</param>
        public TimeSpan(long days, long hours, long minutes, long seconds, double milliseconds)
        {
            if (double.IsNaN(milliseconds))
            {
                GD.PushError("Cannot create a TimeSpan from NAN, it is zero.");
                return;
            }

            _totalMicroseconds = Limit(((Int128)days * Day) + ((Int128)hours * Hour) + ((Int128)minutes * Minute)
                + ((Int128)seconds * Second) + Round(milliseconds * Millisecond));
        }

        /// <summary>
        /// Creates a duration from days. A value out of range gives the largest or smallest value,
        /// <see cref="double.NaN"/> gives zero, both with an error.
        /// </summary>
        /// <param name="days">The number of days, 1.5 gives 36 hours.</param>
        /// <returns>The duration, rounded to the nearest microsecond.</returns>
        public static TimeSpan FromDays(double days) => FromUnit(days, Day);

        /// <summary>
        /// Creates a duration from hours. A value out of range gives the largest or smallest value,
        /// <see cref="double.NaN"/> gives zero, both with an error.
        /// </summary>
        /// <param name="hours">The number of hours.</param>
        /// <returns>The duration, rounded to the nearest microsecond.</returns>
        public static TimeSpan FromHours(double hours) => FromUnit(hours, Hour);

        /// <summary>
        /// Creates a duration from minutes. A value out of range gives the largest or smallest value,
        /// <see cref="double.NaN"/> gives zero, both with an error.
        /// </summary>
        /// <param name="minutes">The number of minutes, 90 gives 1 hour and 30 minutes.</param>
        /// <returns>The duration, rounded to the nearest microsecond.</returns>
        public static TimeSpan FromMinutes(double minutes) => FromUnit(minutes, Minute);

        /// <summary>
        /// Creates a duration from seconds. A value out of range gives the largest or smallest value,
        /// <see cref="double.NaN"/> gives zero, both with an error.
        /// </summary>
        /// <param name="seconds">The number of seconds, 0.5 gives 500 ms.</param>
        /// <returns>The duration, rounded to the nearest microsecond.</returns>
        public static TimeSpan FromSeconds(double seconds) => FromUnit(seconds, Second);

        /// <summary>
        /// Creates a duration from milliseconds. A value out of range gives the largest or smallest value,
        /// <see cref="double.NaN"/> gives zero, both with an error.
        /// </summary>
        /// <param name="milliseconds">The number of milliseconds, 2.4 gives 2400 microseconds.</param>
        /// <returns>The duration, rounded to the nearest microsecond.</returns>
        public static TimeSpan FromMilliseconds(double milliseconds) => FromUnit(milliseconds, Millisecond);

        /// <summary>
        /// Creates a duration from microseconds. Every number is in range.
        /// </summary>
        /// <param name="microseconds">The number of microseconds, 2400 gives 2.4 ms.</param>
        /// <returns>The duration.</returns>
        public static TimeSpan FromMicroseconds(long microseconds)
        {
            TimeSpan span = default;
            span._totalMicroseconds = microseconds;
            return span;
        }

        /// <summary>
        /// Creates a duration from the fixed text that <see cref="ToString()"/> gives, for example
        /// <c>04:00:00</c>, <c>2.03:30:00</c>, <c>-02:00:00</c> or <c>00:00:00.002400</c>.
        /// A wrong text such as <c>4 hours</c> gives zero, a text out of range the largest or smallest value,
        /// both with an error and never with an exception.
        /// </summary>
        /// <remarks>
        /// The form is <c>[-][days.]hours:minutes:seconds[.fraction]</c>. Hours go from 0 to 23, minutes and seconds
        /// from 0 to 59, with one or two digits. The fraction has one to seven digits, the seventh is dropped.
        /// Spaces around the text are ignored.
        /// </remarks>
        /// <param name="text">The text to read.</param>
        /// <returns>The duration.</returns>
        public static TimeSpan Parse(string text)
        {
            text ??= "";
            if (!TryRead(StripEdges(text), out Int128 microseconds))
            {
                GD.PushError($"Cannot read \"{text}\" as a TimeSpan, it is zero. The form is [-][days.]hours:minutes:seconds[.fraction].");
                return default;
            }

            return FromMicroseconds(Limit(microseconds));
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

        // Reads `[-][days.]hours:minutes:seconds[.fraction]`.
        private static bool TryRead(ReadOnlySpan<char> text, out Int128 microseconds)
        {
            microseconds = 0;
            int position = 0;
            bool negative = ReadCharacter(text, ref position, '-');

            long days = 0;
            int digits = ReadNumber(text, ref position, out long hours);
            if (digits > 0 && ReadCharacter(text, ref position, '.'))
            {
                days = hours;
                digits = ReadNumber(text, ref position, out hours);
            }

            if (digits < 1 || digits > 2 || hours > 23
                || !ReadSixtieth(text, ref position, out long minutes)
                || !ReadSixtieth(text, ref position, out long seconds))
            {
                return false;
            }

            long fraction = 0;
            if (ReadCharacter(text, ref position, '.'))
            {
                digits = ReadNumber(text, ref position, out fraction);
                if (digits < 1 || digits > 7)
                {
                    return false;
                }

                for (; digits < 6; digits++)
                {
                    fraction *= 10;
                }

                if (digits == 7)
                {
                    fraction /= 10;
                }
            }

            microseconds = ((Int128)days * Day) + (hours * Hour) + (minutes * Minute) + (seconds * Second) + fraction;
            if (negative)
            {
                microseconds = -microseconds;
            }

            return position == text.Length;
        }

        // Reads `:` and a number from 0 to 59.
        private static bool ReadSixtieth(ReadOnlySpan<char> text, ref int position, out long number)
        {
            number = 0;
            return ReadCharacter(text, ref position, ':')
                && ReadNumber(text, ref position, out number) is 1 or 2
                && number <= 59;
        }

        // Returns how many digits there are. A number too large for every TimeSpan stops growing.
        private static int ReadNumber(ReadOnlySpan<char> text, ref int position, out long number)
        {
            int start = position;
            number = 0;
            while (position < text.Length && char.IsAsciiDigit(text[position]))
            {
                if (number < 1000000000)
                {
                    number = (number * 10) + (text[position] - '0');
                }

                position++;
            }

            return position - start;
        }

        private static bool ReadCharacter(ReadOnlySpan<char> text, ref int position, char character)
        {
            if (position >= text.Length || text[position] != character)
            {
                return false;
            }

            position++;
            return true;
        }

        /// <summary>
        /// Adds days to this duration itself, only positive numbers. 1 day plus 2 days gives 3 days.
        /// A negative number or <see cref="double.NaN"/> changes nothing, a result out of range stays at the largest value,
        /// both with an error.
        /// </summary>
        /// <remarks>
        /// On a property, such as <c>chest.WaitTime</c>, this changes only a copy. Use <c>+=</c> there.
        /// </remarks>
        /// <param name="days">The number of days, 0 or more.</param>
        public void AddDays(double days) => AddUnit(days, Day);

        /// <summary>
        /// Adds hours to this duration itself, only positive numbers. 30 minutes plus 1 hour gives 90 minutes.
        /// A negative number or <see cref="double.NaN"/> changes nothing, a result out of range stays at the largest value,
        /// both with an error.
        /// </summary>
        /// <remarks>
        /// On a property, such as <c>chest.WaitTime</c>, this changes only a copy. Use <c>+=</c> there.
        /// </remarks>
        /// <param name="hours">The number of hours, 0 or more.</param>
        public void AddHours(double hours) => AddUnit(hours, Hour);

        /// <summary>
        /// Adds minutes to this duration itself, only positive numbers. 90 minutes plus 10 minutes gives 1 hour and 40 minutes.
        /// A negative number or <see cref="double.NaN"/> changes nothing, a result out of range stays at the largest value,
        /// both with an error.
        /// </summary>
        /// <remarks>
        /// On a property, such as <c>chest.WaitTime</c>, this changes only a copy. Use <c>+=</c> there.
        /// </remarks>
        /// <param name="minutes">The number of minutes, 0 or more.</param>
        public void AddMinutes(double minutes) => AddUnit(minutes, Minute);

        /// <summary>
        /// Adds seconds to this duration itself, only positive numbers. 1 minute plus 30 seconds gives 90 seconds.
        /// A negative number or <see cref="double.NaN"/> changes nothing, a result out of range stays at the largest value,
        /// both with an error.
        /// </summary>
        /// <remarks>
        /// On a property, such as <c>chest.WaitTime</c>, this changes only a copy. Use <c>+=</c> there.
        /// </remarks>
        /// <param name="seconds">The number of seconds, 0 or more.</param>
        public void AddSeconds(double seconds) => AddUnit(seconds, Second);

        /// <summary>
        /// Adds milliseconds to this duration itself, only positive numbers. 1 second plus 500 ms gives 1.5 seconds.
        /// A negative number or <see cref="double.NaN"/> changes nothing, a result out of range stays at the largest value,
        /// both with an error.
        /// </summary>
        /// <remarks>
        /// On a property, such as <c>chest.WaitTime</c>, this changes only a copy. Use <c>+=</c> there.
        /// </remarks>
        /// <param name="milliseconds">The number of milliseconds, 0 or more.</param>
        public void AddMilliseconds(double milliseconds) => AddUnit(milliseconds, Millisecond);

        /// <summary>
        /// Adds microseconds to this duration itself, only positive numbers. 2 ms plus 400 microseconds gives 2.4 ms.
        /// A negative number changes nothing, a result out of range stays at the largest value,
        /// both with an error.
        /// </summary>
        /// <remarks>
        /// On a property, such as <c>chest.WaitTime</c>, this changes only a copy. Use <c>+=</c> there.
        /// </remarks>
        /// <param name="microseconds">The number of microseconds, 0 or more.</param>
        public void AddMicroseconds(long microseconds)
        {
            if (microseconds < 0)
            {
                GD.PushError(AddError);
                return;
            }

            _totalMicroseconds = Limit((Int128)_totalMicroseconds + microseconds);
        }

        /// <summary>
        /// Subtracts days from this duration itself, only positive numbers. 3 days minus 2 days gives 1 day.
        /// A negative number or <see cref="double.NaN"/> changes nothing, a result out of range stays at the smallest value,
        /// both with an error.
        /// </summary>
        /// <remarks>
        /// On a property, such as <c>chest.WaitTime</c>, this changes only a copy. Use <c>-=</c> there.
        /// </remarks>
        /// <param name="days">The number of days, 0 or more.</param>
        public void SubtractDays(double days) => SubtractUnit(days, Day);

        /// <summary>
        /// Subtracts hours from this duration itself, only positive numbers. 1 hour minus 3 hours gives -2 hours.
        /// A negative number or <see cref="double.NaN"/> changes nothing, a result out of range stays at the smallest value,
        /// both with an error.
        /// </summary>
        /// <remarks>
        /// On a property, such as <c>chest.WaitTime</c>, this changes only a copy. Use <c>-=</c> there.
        /// </remarks>
        /// <param name="hours">The number of hours, 0 or more.</param>
        public void SubtractHours(double hours) => SubtractUnit(hours, Hour);

        /// <summary>
        /// Subtracts minutes from this duration itself, only positive numbers. 90 minutes minus 10 minutes gives 1 hour and 20 minutes.
        /// A negative number or <see cref="double.NaN"/> changes nothing, a result out of range stays at the smallest value,
        /// both with an error.
        /// </summary>
        /// <remarks>
        /// On a property, such as <c>chest.WaitTime</c>, this changes only a copy. Use <c>-=</c> there.
        /// </remarks>
        /// <param name="minutes">The number of minutes, 0 or more.</param>
        public void SubtractMinutes(double minutes) => SubtractUnit(minutes, Minute);

        /// <summary>
        /// Subtracts seconds from this duration itself, only positive numbers. 90 seconds minus 30 seconds gives 1 minute.
        /// A negative number or <see cref="double.NaN"/> changes nothing, a result out of range stays at the smallest value,
        /// both with an error.
        /// </summary>
        /// <remarks>
        /// On a property, such as <c>chest.WaitTime</c>, this changes only a copy. Use <c>-=</c> there.
        /// </remarks>
        /// <param name="seconds">The number of seconds, 0 or more.</param>
        public void SubtractSeconds(double seconds) => SubtractUnit(seconds, Second);

        /// <summary>
        /// Subtracts milliseconds from this duration itself, only positive numbers. 1.5 seconds minus 500 ms gives 1 second.
        /// A negative number or <see cref="double.NaN"/> changes nothing, a result out of range stays at the smallest value,
        /// both with an error.
        /// </summary>
        /// <remarks>
        /// On a property, such as <c>chest.WaitTime</c>, this changes only a copy. Use <c>-=</c> there.
        /// </remarks>
        /// <param name="milliseconds">The number of milliseconds, 0 or more.</param>
        public void SubtractMilliseconds(double milliseconds) => SubtractUnit(milliseconds, Millisecond);

        /// <summary>
        /// Subtracts microseconds from this duration itself, only positive numbers. 2.4 ms minus 400 microseconds gives 2 ms.
        /// A negative number changes nothing, a result out of range stays at the smallest value,
        /// both with an error.
        /// </summary>
        /// <remarks>
        /// On a property, such as <c>chest.WaitTime</c>, this changes only a copy. Use <c>-=</c> there.
        /// </remarks>
        /// <param name="microseconds">The number of microseconds, 0 or more.</param>
        public void SubtractMicroseconds(long microseconds)
        {
            if (microseconds < 0)
            {
                GD.PushError(SubtractError);
                return;
            }

            _totalMicroseconds = Limit((Int128)_totalMicroseconds - microseconds);
        }

        private void AddUnit(double value, long unit)
        {
            if (double.IsNaN(value) || value < 0)
            {
                GD.PushError(AddError);
                return;
            }

            _totalMicroseconds = Limit(_totalMicroseconds + Round(value * unit));
        }

        private void SubtractUnit(double value, long unit)
        {
            if (double.IsNaN(value) || value < 0)
            {
                GD.PushError(SubtractError);
                return;
            }

            _totalMicroseconds = Limit(_totalMicroseconds + Round(-value * unit));
        }

        private static TimeSpan FromUnit(double value, long unit)
        {
            if (double.IsNaN(value))
            {
                GD.PushError("Cannot create a TimeSpan from NAN, it is zero.");
                return default;
            }

            return FromMicroseconds(Limit(Round(value * unit)));
        }

        private void SetPart(long oldPart, long newPart, long unit)
        {
            _totalMicroseconds = Limit(_totalMicroseconds - ((Int128)oldPart * unit) + ((Int128)newPart * unit));
        }

        // Half a microsecond is rounded away from zero, as in C++. 1e36 is out of range in every sum and fits into 128 bits.
        private static Int128 Round(double microseconds)
        {
            return (Int128)Math.Clamp(Math.Round(microseconds, MidpointRounding.AwayFromZero), -1e36, 1e36);
        }

        // Only an end result is limited, never a step on the way.
        private static long Limit(Int128 microseconds)
        {
            if (microseconds > long.MaxValue)
            {
                GD.PushError("The TimeSpan is too large, it stays at the largest value.");
                return long.MaxValue;
            }

            if (microseconds < long.MinValue)
            {
                GD.PushError("The TimeSpan is too small, it stays at the smallest value.");
                return long.MinValue;
            }

            return (long)microseconds;
        }

        /// <summary>
        /// Converts a <see cref="System.TimeSpan"/> of .NET to a <see cref="TimeSpan"/>.
        /// .NET counts in 100 ns, a rest below 1 microsecond is cut off.
        /// To calculate with or compare both types, convert one side first.
        /// </summary>
        /// <param name="value">The duration of .NET.</param>
        public static implicit operator TimeSpan(System.TimeSpan value)
        {
            return FromMicroseconds(value.Ticks / System.TimeSpan.TicksPerMicrosecond);
        }

        /// <summary>
        /// Converts a <see cref="TimeSpan"/> to a <see cref="System.TimeSpan"/> of .NET.
        /// A duration too long for .NET, about 29,000 years, stays at its largest or smallest value,
        /// with an error.
        /// To calculate with or compare both types, convert one side first.
        /// </summary>
        /// <param name="value">The duration to convert.</param>
        public static implicit operator System.TimeSpan(TimeSpan value)
        {
            if (value._totalMicroseconds > MaxNetMicroseconds)
            {
                GD.PushError("The TimeSpan is too large for .NET, it stays at the largest value.");
                return System.TimeSpan.MaxValue;
            }

            if (value._totalMicroseconds < -MaxNetMicroseconds)
            {
                GD.PushError("The TimeSpan is too small for .NET, it stays at the smallest value.");
                return System.TimeSpan.MinValue;
            }

            return new System.TimeSpan(value._totalMicroseconds * System.TimeSpan.TicksPerMicrosecond);
        }

        /// <summary>
        /// Adds two durations. 1 hour and 30 minutes give 90 minutes.
        /// A result out of range stays at the largest or smallest value, with an error.
        /// </summary>
        /// <param name="left">The left duration.</param>
        /// <param name="right">The right duration.</param>
        /// <returns>The sum of both durations.</returns>
        public static TimeSpan operator +(TimeSpan left, TimeSpan right)
        {
            return FromMicroseconds(Limit((Int128)left._totalMicroseconds + right._totalMicroseconds));
        }

        /// <summary>
        /// Subtracts one duration from another. 1 hour minus 3 hours gives -2 hours.
        /// A result out of range stays at the largest or smallest value, with an error.
        /// </summary>
        /// <param name="left">The left duration.</param>
        /// <param name="right">The right duration.</param>
        /// <returns>The left duration without the right one.</returns>
        public static TimeSpan operator -(TimeSpan left, TimeSpan right)
        {
            return FromMicroseconds(Limit((Int128)left._totalMicroseconds - right._totalMicroseconds));
        }

        /// <summary>
        /// Gives the same length with the other sign.
        /// The smallest value gives the largest one, with an error.
        /// </summary>
        /// <param name="span">The duration to negate.</param>
        /// <returns>The negated duration.</returns>
        public static TimeSpan operator -(TimeSpan span)
        {
            return FromMicroseconds(Limit(-(Int128)span._totalMicroseconds));
        }

        /// <summary>
        /// Returns <see langword="true"/> if both durations have the same length.
        /// </summary>
        /// <param name="left">The left duration.</param>
        /// <param name="right">The right duration.</param>
        /// <returns>Whether or not the durations are equal.</returns>
        public static bool operator ==(TimeSpan left, TimeSpan right)
        {
            return left._totalMicroseconds == right._totalMicroseconds;
        }

        /// <summary>
        /// Returns <see langword="true"/> if the lengths of the durations differ.
        /// </summary>
        /// <param name="left">The left duration.</param>
        /// <param name="right">The right duration.</param>
        /// <returns>Whether or not the durations are different.</returns>
        public static bool operator !=(TimeSpan left, TimeSpan right)
        {
            return left._totalMicroseconds != right._totalMicroseconds;
        }

        /// <summary>
        /// Returns <see langword="true"/> if the left duration is shorter. -2 hours are less than zero.
        /// </summary>
        /// <param name="left">The left duration.</param>
        /// <param name="right">The right duration.</param>
        /// <returns>Whether or not the left duration is shorter.</returns>
        public static bool operator <(TimeSpan left, TimeSpan right)
        {
            return left._totalMicroseconds < right._totalMicroseconds;
        }

        /// <summary>
        /// Returns <see langword="true"/> if the left duration is shorter or equal.
        /// </summary>
        /// <param name="left">The left duration.</param>
        /// <param name="right">The right duration.</param>
        /// <returns>Whether or not the left duration is shorter or equal.</returns>
        public static bool operator <=(TimeSpan left, TimeSpan right)
        {
            return left._totalMicroseconds <= right._totalMicroseconds;
        }

        /// <summary>
        /// Returns <see langword="true"/> if the left duration is longer.
        /// </summary>
        /// <param name="left">The left duration.</param>
        /// <param name="right">The right duration.</param>
        /// <returns>Whether or not the left duration is longer.</returns>
        public static bool operator >(TimeSpan left, TimeSpan right)
        {
            return left._totalMicroseconds > right._totalMicroseconds;
        }

        /// <summary>
        /// Returns <see langword="true"/> if the left duration is longer or equal.
        /// </summary>
        /// <param name="left">The left duration.</param>
        /// <param name="right">The right duration.</param>
        /// <returns>Whether or not the left duration is longer or equal.</returns>
        public static bool operator >=(TimeSpan left, TimeSpan right)
        {
            return left._totalMicroseconds >= right._totalMicroseconds;
        }

        /// <summary>
        /// Compares this duration with another one, for example to sort an array.
        /// </summary>
        /// <param name="other">The other duration.</param>
        /// <returns>A negative number if this duration is shorter, 0 if both are equal, else a positive number.</returns>
        public readonly int CompareTo(TimeSpan other)
        {
            return _totalMicroseconds.CompareTo(other._totalMicroseconds);
        }

        /// <summary>
        /// Returns <see langword="true"/> if <paramref name="obj"/> is a <see cref="TimeSpan"/> of the same length.
        /// A <see cref="System.TimeSpan"/> as an object is never equal.
        /// </summary>
        /// <param name="obj">The object to compare with.</param>
        /// <returns>Whether or not the duration and the object are equal.</returns>
        public override readonly bool Equals([NotNullWhen(true)] object? obj)
        {
            return obj is TimeSpan other && Equals(other);
        }

        /// <summary>
        /// Returns <see langword="true"/> if both durations have the same length.
        /// </summary>
        /// <param name="other">The other duration.</param>
        /// <returns>Whether or not the durations are equal.</returns>
        public readonly bool Equals(TimeSpan other)
        {
            return _totalMicroseconds == other._totalMicroseconds;
        }

        /// <summary>
        /// Serves as the hash function for <see cref="TimeSpan"/>.
        /// </summary>
        /// <returns>A hash code for this duration.</returns>
        public override readonly int GetHashCode()
        {
            return _totalMicroseconds.GetHashCode();
        }

        /// <summary>
        /// Converts this duration to the fixed text: <c>01:30:00</c>, with days <c>2.03:30:00</c>,
        /// with fractions of a second <c>00:00:00.002400</c>, negative <c>-02:00:00</c>.
        /// <see cref="Parse"/> reads it back.
        /// </summary>
        /// <returns>The fixed text of this duration.</returns>
        public override readonly string ToString()
        {
            ulong magnitude = Magnitude();
            ulong days = magnitude / Day;
            ulong fraction = magnitude % Second;

            var text = new StringBuilder(_totalMicroseconds < 0 ? "-" : "");
            if (days > 0)
            {
                text.Append(Digits(days, 1)).Append('.');
            }

            text.Append(Digits(magnitude / Hour % 24, 2)).Append(':');
            text.Append(Digits(magnitude / Minute % 60, 2)).Append(':');
            text.Append(Digits(magnitude / Second % 60, 2));
            if (fraction > 0)
            {
                text.Append('.').Append(Digits(fraction, 6));
            }

            return text.ToString();
        }

        /// <summary>
        /// Converts this duration to text in your own <paramref name="format"/>: 4 hours with <c>hh:mm</c>
        /// give <c>04:00</c>. Unlike <see cref="System.TimeSpan"/>, it keeps the minus of a negative duration.
        /// A wrong format, such as <c>hh:xx</c>, <c>hhh</c> or an open quote, gives an error and the fixed text
        /// of <see cref="ToString()"/>, never an exception.
        /// </summary>
        /// <remarks>
        /// The letters are <c>d</c> to <c>dddddddd</c> for days, <c>h</c>, <c>m</c> and <c>s</c>, also twice,
        /// for hours, minutes and seconds, <c>f</c> to <c>fffffff</c> for digits of the fraction and <c>F</c>
        /// to <c>FFFFFFF</c> for the same without zeros at the end. Text in single or double quotes and a character
        /// after a backslash stay as they are. Nothing is rounded.
        /// <see langword="null"/>, an empty format and <c>c</c> give the fixed text.
        /// Call this method directly: <c>$"{span:hh}"</c> ignores the format and shows the fixed text.
        /// </remarks>
        /// <param name="format">The format of the text.</param>
        /// <returns>The text of this duration.</returns>
        public readonly string ToString(string? format)
        {
            if (string.IsNullOrEmpty(format) || format == "c")
            {
                return ToString();
            }

            ulong magnitude = Magnitude();
            var text = new StringBuilder(_totalMicroseconds < 0 ? "-" : "");
            int position = 0;
            while (position < format.Length)
            {
                char character = format[position];

                if (character is '\'' or '"')
                {
                    int end = format.IndexOf(character, position + 1);
                    if (end < 0)
                    {
                        GD.PushError($"The TimeSpan format \"{format}\" has an open quote, the fixed text is used.");
                        return ToString();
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
                    // A `%` in front of a single letter changes nothing.
                    if (character != '%' || CountLetters(format, position + 1) != 1)
                    {
                        text.Append(character);
                    }

                    position++;
                    continue;
                }

                int count = CountLetters(format, position);
                int maxCount = letter.Value switch
                {
                    'd' => 8,
                    'h' or 'm' or 's' => 2,
                    'f' or 'F' => 7,
                    _ => 0,
                };
                if (count > maxCount)
                {
                    GD.PushError($"The TimeSpan format \"{format}\" has an unknown letter or too many of \"{letter}\", the fixed text is used.");
                    return ToString();
                }

                position += count;
                text.Append(character switch
                {
                    'd' => Digits(magnitude / Day, count),
                    'h' => Digits(magnitude / Hour % 24, count),
                    'm' => Digits(magnitude / Minute % 60, count),
                    's' => Digits(magnitude / Second % 60, count),
                    'f' => FractionDigits(magnitude, count),
                    _ => FractionDigits(magnitude, count).TrimEnd('0'),
                });
            }

            return text.ToString();
        }

        // The size without the sign. It also fits for the smallest value.
        private readonly ulong Magnitude() => (ulong)Int128.Abs(_totalMicroseconds);

        // At least that many digits, the same in every language of the computer.
        private static string Digits(ulong number, int digits)
        {
            return number.ToString(CultureInfo.InvariantCulture).PadLeft(digits, '0');
        }

        // Seven digits as in .NET, the last one is always 0.
        private static string FractionDigits(ulong magnitude, int count)
        {
            return Digits(magnitude % Second * 10, 7)[..count];
        }

        // Letters of every language. C++ asks for the start of a Unicode identifier instead, which differs only for rare
        // characters such as U+0E33 and U+2118. Half of a surrogate pair is none.
        private static bool TryGetLetter(string format, int position, out Rune letter)
        {
            letter = default;
            return position < format.Length && Rune.TryGetRuneAt(format, position, out letter)
                && (Rune.IsLetter(letter) || Rune.GetUnicodeCategory(letter) == UnicodeCategory.LetterNumber);
        }

        // Returns how many times the letter at `position` follows itself, 0 if there is none.
        private static int CountLetters(string format, int position)
        {
            int count = 0;
            if (TryGetLetter(format, position, out Rune first))
            {
                do
                {
                    count++;
                    position += first.Utf16SequenceLength;
                }
                while (TryGetLetter(format, position, out Rune next) && next == first);
            }

            return count;
        }
    }
}
