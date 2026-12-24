x <- c(3, 1, 2)
x
names(x) <- c("a", "b", "c")
print(sort(x))
print(rev(x)[["a"]])
print(x[x > 1])
cat(paste("n", 1:3, sep = "-", collapse = " "), "\n")
print(seq(0, 1, by = 0.25))
print(sprintf("%05.1f|%s|%d", 2.25, "t", 7L))
s <- list(name = "Ann", tags = c("x", "y"))
s$age <- 30
print(names(s))
print(length(s$tags))
df <- data.frame(region = c("N", "S", "N", "E"), amount = c(10, 20, 30.5, NA), stringsAsFactors = FALSE)
print(df)
print(df[df$region == "N", "amount"])
print(aggregate(amount ~ region, data = df, FUN = sum))
print(tapply(df$amount, df$region, sum))
df$double <- df$amount * 2
print(nrow(df[!is.na(df$double) & df$double > 30, ]))
summary(df$amount)
summary(df[, c("region", "amount")])
print(sapply(1:3, function(i) i^2))
print(Reduce(`+`, 1:4, accumulate = TRUE))
f <- function(n, by = 2) {
  if (n <= 0) return("none")
  total <- 0
  for (i in seq_len(n)) {
    if (i %% by == 0) next
    total <- total + i
  }
  total
}
f(5)
f(by = 3, n = 5)
f(0)
r <- tryCatch(stop("broken"), error = function(e) conditionMessage(e), finally = cat("done\n"))
print(r)
print(switch("b", a = "first", b = , c = "second", "other"))
print(gsub("[aeiou]", "_", "statistics"))
print(regmatches("a1b22", gregexpr("[0-9]+", "a1b22"))[[1]])
print(strsplit("2026-01-31", "-")[[1]][2])
print(format(as.Date("2026-01-31") + 1, "%d/%m/%Y"))
print(format(1234567.891, big.mark = ",", nsmall = 2))
print(5 %/% 2); print(-5 %/% 2); print(-5 %% 3)
i <- 0
repeat { i <- i + 1; if (i == 3) break }
i
m <- merge(data.frame(k = 1:2, a = c("p", "q")), data.frame(k = c(2, 1), b = c(TRUE, FALSE)))
print(m)
print(is.null(NULL)); print(NA > 1); print(any(x > 2)); print(which(x == 2))
print(do.call(rbind, lapply(1:2, function(i) data.frame(i = i, sq = i * i))))
count <- 0
add <- function() { count <<- count + 1; invisible(count) }
add(); add()
count
