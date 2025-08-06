module.exports = {
  testEnvironment: 'node',
  roots: ['<rootDir>/../tests/server'],
  testMatch: ['**/*.test.js'],
  collectCoverageFrom: [
    '<rootDir>/src/**/*.js'
  ],
  coverageDirectory: 'coverage',
  testTimeout: 10000
};