// exponential_distribution
#include <iostream>
#include <random>

double expon(double lambda);
double rand_val(double lower, double upper);

// Generate exponentially distributed random value. Each value represents the
// interval between two random events that are independent but statistically
// defined by a constant average rate of occurrence (lambda parameter).
double expon(double lambda) {
  double z = 0;

  // We want 0.0 < z < 1.0.
  while ((z == 0.0) || (z == 1.0)) {
    z = rand_val(0.0, 1.0);
  }

  return -log(z) * (1 / lambda);
}

// Generate uniformly distributed random value within a range.
double rand_val(double lower, double upper) {
  return ((upper - lower) * ((double)rand() / RAND_MAX)) + lower;
}

int main() {
  const int nrolls = 10000;   // number of experiments
  const int nstars = 100;     // maximum number of stars to distribute
  const int nintervals = 10;  // number of intervals

  const int min_vertex_id = 0;
  const int max_vertex_id = 10;

  std::default_random_engine generator;

  double lambda = 3.5;
  std::exponential_distribution<double> distribution(lambda);

  // log normal mean is shifted 1 units to the left.
  double log_mean = min_vertex_id - 1.0;
  double log_stddev = log(sqrt(max_vertex_id * 5.0));
  std::cout << "lognormal mean = " << log_mean << ", stddev = " << log_stddev
            << std::endl;
  std::lognormal_distribution<double> log_distribution(log_mean, log_stddev);

  int p[nintervals] = {};
  int p2[nintervals] = {};
  int lp[nintervals] = {};

  size_t valid_rolls = 0;
  size_t valid_rolls2 = 0;
  size_t log_valid_rolls = 0;
  for (int i = 0; i < nrolls; ++i) {
    double number = distribution(generator);
    if (number < 1.0) {
      ++p[int(nintervals * number)];
      ++valid_rolls;
    }

    double number2 = expon(lambda);
    if (number2 < 1.0) {
      ++p2[int(nintervals * number2)];
      ++valid_rolls2;
    }

    double log_number = log_distribution(generator);
    if ((log_number >= min_vertex_id) && (log_number < max_vertex_id)) {
      ++lp[int(log_number)];
      ++log_valid_rolls;
    }
  }

  std::cout << std::fixed;
  std::cout.precision(1);

  std::cout << "valid rolls = " << valid_rolls << std::endl;
  std::cout << "exponential_distribution (" << mean << "):" << std::endl;
  for (int i = 0; i < nintervals; ++i) {
    std::cout << float(i) / nintervals << "-" << float(i + 1) / nintervals
              << ": ";
    std::cout << std::string(p[i] * nstars / nrolls, '*') << std::endl;
  }

  std::cout << std::endl
            << "valid rolls (expon) = " << valid_rolls2 << std::endl;
  std::cout << "expon(" << lambda << "):" << std::endl;
  for (int i = 0; i < nintervals; ++i) {
    std::cout << float(i) / nintervals << "-" << float(i + 1) / nintervals
              << ": ";
    std::cout << std::string(p2[i] * nstars / nrolls, '*') << std::endl;
  }

  std::cout << std::endl << "valid rolls = " << log_valid_rolls << std::endl;
  std::cout << "lognormal_distribution (0.0,1.0):" << std::endl;
  for (int i = 0; i < nintervals; ++i) {
    std::cout << i << "-" << (i + 1) << ": ";
    std::cout << std::string(lp[i] * nstars / nrolls, '*') << std::endl;
  }

  return 0;
}
