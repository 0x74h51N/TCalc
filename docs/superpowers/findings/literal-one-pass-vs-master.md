# Literal one-pass reader: measurements

The `<charconv>` reader of `literal_value` (Approach 1, [spec](../specs/2026-12-14-number-token-parts-design.md)) on branch `refactor/number-token-parts`, measured against the commit before it and against master.

## Against `5d09a31` (2026-12-15)

Release build (`-O3`), measured sequentially under controlled CPU conditions against restored `HEAD` (`5d09a31`, before Approach 1) on branch `refactor/number-token-parts`.

### Iterated Sum Literal Eval

| Case    | Rounds | `5d09a31` ms | Approach 1 ms | Diff ms  | Diff % |
| ------- | ------ | ------------ | ------------- | -------- | ------ |
| simple  | 60     | 19.0463      | 17.9289       | -1.1174  | -5.9   |
| medium  | 40     | 47.0753      | 44.6843       | -2.3910  | -5.1   |
| complex | 20     | 65.5535      | 58.6876       | -6.8659  | -10.5  |
| heavy   | 10     | 233.6317     | 217.6282      | -16.0034 | -6.8   |
| sick    | 10     | 232.1346     | 219.3267      | -12.8079 | -5.5   |

### Iterated Sum Literal

| Case    | Rounds | `5d09a31` ms | Approach 1 ms | Diff ms  | Diff % |
| ------- | ------ | ------------ | ------------- | -------- | ------ |
| simple  | 60     | 18.9647      | 17.3135       | -1.6512  | -8.7   |
| medium  | 40     | 47.2548      | 43.0507       | -4.2040  | -8.9   |
| complex | 20     | 64.3501      | 61.2851       | -3.0650  | -4.8   |
| heavy   | 10     | 232.2752     | 224.1824      | -8.0928  | -3.5   |
| sick    | 10     | 232.2091     | 217.1662      | -15.0429 | -6.5   |

### Iterated Sum Literal Tokenize (control)

| Case    | Rounds | `5d09a31` ms | Approach 1 ms | Diff ms | Diff % |
| ------- | ------ | ------------ | ------------- | ------- | ------ |
| simple  | 120    | 0.0019       | 0.0018        | -0.0000 | -2.2   |
| medium  | 120    | 0.0022       | 0.0022        | -0.0000 | -1.2   |
| complex | 120    | 0.0027       | 0.0028        | +0.0000 | +1.3   |
| heavy   | 120    | 0.0033       | 0.0032        | -0.0001 | -2.9   |
| sick    | 120    | 0.0035       | 0.0034        | -0.0001 | -2.9   |

### Collection E2E `[scalar]`

| Case           | Rounds | `5d09a31` ms | Approach 1 ms | Diff ms | Diff % |
| -------------- | ------ | ------------ | ------------- | ------- | ------ |
| simple (10)    | 120    | 0.0034       | 0.0028        | -0.0006 | -18.5  |
| medium (100)   | 120    | 0.0206       | 0.0143        | -0.0063 | -30.7  |
| complex (1000) | 120    | 0.1923       | 0.1284        | -0.0639 | -33.2  |
| heavy (10000)  | 10     | 1.9889       | 1.2969        | -0.6920 | -34.8  |
| sick (25000)   | 10     | 5.1616       | 3.4339        | -1.7277 | -33.5  |

### Collection Aggregation HOT

| Case                        | Rounds | `5d09a31` ms | Approach 1 ms | Diff ms | Diff % |
| --------------------------- | ------ | ------------ | ------------- | ------- | ------ |
| simple-mean-decimal (10)    | 120    | 0.0146       | 0.0151        | +0.0005 | +3.4   |
| simple-mean-int (10)        | 120    | 0.0067       | 0.0054        | -0.0013 | -19.2  |
| medium-mean-decimal (100)   | 120    | 0.1386       | 0.0717        | -0.0669 | -48.3  |
| medium-mean-int (100)       | 120    | 0.0609       | 0.0478        | -0.0131 | -21.6  |
| complex-mean-decimal (1000) | 120    | 1.4280       | 0.7323        | -0.6957 | -48.7  |
| complex-mean-int (1000)     | 120    | 0.6318       | 0.4904        | -0.1414 | -22.4  |

### Tokenize-W-Collection `[scalar]` (control)

| Case           | Rounds | `5d09a31` ms | Approach 1 ms | Diff ms | Diff % |
| -------------- | ------ | ------------ | ------------- | ------- | ------ |
| simple (10)    | 120    | 0.0015       | 0.0015        | +0.0001 | +4.1   |
| medium (100)   | 120    | 0.0063       | 0.0065        | +0.0002 | +3.8   |
| complex (1000) | 120    | 0.0538       | 0.0565        | +0.0027 | +5.1   |
| heavy (10000)  | 10     | 0.5515       | 0.5859        | +0.0344 | +6.2   |
| sick (25000)   | 10     | 1.4104       | 1.4970        | +0.0867 | +6.1   |

### Literal read alone

Command: `scripts/native_probe literal ... --time 1000000` (Release build, median ns over 1000000 calls of `literal_value`).

| Literal                  | Type     | `5d09a31` ns | Approach 1 ns | Diff ns | Diff % |
| ------------------------ | -------- | ------------ | ------------- | ------- | ------ |
| 123                      | int      | 32           | 18            | -14     | -43.8  |
| 0.5                      | Rational | 98           | 46            | -52     | -53.1  |
| 3.14159                  | Rational | 165          | 92            | -73     | -44.2  |
| 1.5e-5                   | Rational | 139          | 61            | -78     | -56.1  |
| 2.5e3                    | Rational | 114          | 26            | -88     | -77.2  |
| 1e5                      | float    | 72           | 27            | -45     | -62.5  |
| 1e-3                     | float    | 115          | 28            | -87     | -75.7  |
| 5e-324                   | float    | 229          | 31            | -198    | -86.5  |
| 1e400                    | BigReal  | 150          | 103           | -47     | -31.3  |
| 0.5i                     | complex  | 101          | 29            | -72     | -71.3  |
| 1.5e-5i                  | complex  | 134          | 32            | -102    | -76.1  |
| 0.1000000000000000000    | float    | 321          | 58            | -263    | -81.9  |
| 0.1234567890123456789012 | BigReal  | 943          | 599           | -344    | -36.5  |
