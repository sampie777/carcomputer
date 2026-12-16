#!/bin/bash
set -euo pipefail

progname=$(basename "$0")

ORIG_BRANCH=""
ORIG_MASTER_SHA=""
ORIG_DEVELOP_SHA=""
CREATED_TAG=""
RELEASE_IN_PROGRESS=false
ROLLBACK_ACTIVE=false

function usage {
  cat << HEREDOC

     Usage: $progname [command]

     commands:
       patch                  Release a patch version (0.0.X)
       minor                  Release a minor version (0.X.0)
       major                  Release a major version (X.0.0)
       setversion <version>   Change version to <version>
       -h, --help             Show this help message and exit

HEREDOC
}

function rollback {
  local exit_code=$?
  if [[ "${RELEASE_IN_PROGRESS}" != true || "${ROLLBACK_ACTIVE}" == true ]]; then
    return
  fi
  ROLLBACK_ACTIVE=true
  trap - ERR

  echo "Error: Release failed (exit code ${exit_code}). Rolling back..." >&2

  git merge --abort 2>/dev/null || true
  git rebase --abort 2>/dev/null || true
  git reset --hard 2>/dev/null || true

  if [[ -n "${CREATED_TAG}" ]]; then
    git tag -d "${CREATED_TAG}" 2>/dev/null || true
  fi

  if [[ -n "${ORIG_MASTER_SHA}" ]]; then
    git branch -f master "${ORIG_MASTER_SHA}" 2>/dev/null || true
  fi

  if [[ -n "${ORIG_DEVELOP_SHA}" ]]; then
    git branch -f develop "${ORIG_DEVELOP_SHA}" 2>/dev/null || true
  fi

  if [[ -n "${ORIG_BRANCH}" ]]; then
    git checkout "${ORIG_BRANCH}" 2>/dev/null || true
  fi

  echo "Rollback complete. Repository restored to pre-release state." >&2
  exit "${exit_code}"
}

function preflightCheck {
  if ! git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
    echo "Error: Not inside a git repository." >&2
    exit 1
  fi

  if [[ -n "$(git status --porcelain)" ]]; then
    echo "Error: Working tree is not clean. Commit or stash your changes first." >&2
    exit 1
  fi

  if [[ ! -f "./main/version.h" ]]; then
    echo "Error: ./main/version.h not found." >&2
    exit 1
  fi

  for branch in master develop; do
    if ! git show-ref --verify --quiet "refs/heads/${branch}"; then
      echo "Error: Local branch '${branch}' does not exist." >&2
      exit 1
    fi
  done

  git fetch origin --tags || {
    echo "Error: Failed to fetch from origin." >&2
    exit 1
  }

  for branch in master develop; do
    if git show-ref --verify --quiet "refs/remotes/origin/${branch}"; then
      local behind
      behind=$(git rev-list --count "${branch}..origin/${branch}")
      if [[ "${behind}" -gt 0 ]]; then
        echo "Error: Local branch '${branch}' is behind 'origin/${branch}' by ${behind} commit(s). Pull first." >&2
        exit 1
      fi
    fi
  done

  ORIG_BRANCH=$(git symbolic-ref --short HEAD 2>/dev/null || git rev-parse HEAD)
  ORIG_MASTER_SHA=$(git rev-parse master)
  ORIG_DEVELOP_SHA=$(git rev-parse develop)
  RELEASE_IN_PROGRESS=true
  trap rollback ERR
}

function getCurrentVersion {
  local version
  version=$(grep -E 'APP_VERSION[[:space:]]*=?[[:space:]]*"' ./main/version.h | head -n 1 | awk -F'"' '{print $2}' || true)
  if [[ -z "${version}" ]]; then
    echo "Error: Could not parse APP_VERSION from ./main/version.h." >&2
    exit 1
  fi
  echo "${version}"
}

function validateReleaseTag {
  local version="$1"
  if [[ -z "${version}" ]]; then
    echo "Error: Computed release version is empty." >&2
    exit 1
  fi

  local tag="v${version}"
  if git rev-parse -q --verify "refs/tags/${tag}" >/dev/null 2>&1; then
    echo "Error: Tag '${tag}' already exists." >&2
    exit 1
  fi
}

function setVersion() {
  local version="${1:-}"
  if [[ -z "${version}" ]]; then
    echo "Error: Version argument is required." >&2
    exit 1
  fi

  local tmp_file
  tmp_file=$(mktemp)
  sed -E "s/(APP_VERSION[[:space:]]*=?[[:space:]]*)\"[^\"]*\"/\1\"${version}\"/g" ./main/version.h > "${tmp_file}"
  mv "${tmp_file}" ./main/version.h
}

function releasePatch {
  git checkout master

  # Create patch version
  local current_version release_version
  current_version=$(getCurrentVersion)
  release_version=$(echo "${current_version}" | sed 's/v//g' | awk -F'.' '{print $1"."$2"."$3+1}')
  validateReleaseTag "${release_version}"

  git merge develop

  setVersion "${release_version}"

  commitAndTagRelease "${release_version}"
}

function releaseMinor {
  git checkout master
  git merge develop

  # Create minor version
  local current_version release_version
  current_version=$(getCurrentVersion)
  release_version=$(echo "${current_version}" | sed 's/v//g' | awk -F'.' '{print $1"."$2".0"}')
  validateReleaseTag "${release_version}"

  setVersion "${release_version}"

  commitAndTagRelease "${release_version}"
}

function releaseMajor {
  git checkout master
  git merge develop

  # Create major version
  local current_version release_version
  current_version=$(getCurrentVersion)
  release_version=$(echo "${current_version}" | sed 's/v//g' | awk -F'.' '{print $1+1".0.0"}')
  validateReleaseTag "${release_version}"

  setVersion "${release_version}"

  commitAndTagRelease "${release_version}"
}

function commitAndTagRelease {
  local release_version="$1"
  echo "Release version: ${release_version}"

  git add main/version.h
  git commit -m "version release: ${release_version}"
  git tag "v${release_version}"
  CREATED_TAG="v${release_version}"
}

function setNextDevelopmentVersion {
  git checkout develop
  git rebase master

  # Generate next (minor) development version
  local current_version dev_version
  current_version=$(getCurrentVersion)
  dev_version=$(echo "${current_version}" | sed 's/v//g' | awk -F'.' '{print $1"."$2+1".0-SNAPSHOT"}')

  echo "Next development version: ${dev_version}"
  setVersion "${dev_version}"

  git add main/version.h
  git commit -m "next development version"
}

function pushRelease {
  git push --atomic origin master develop "${CREATED_TAG}"
  RELEASE_IN_PROGRESS=false
  trap - ERR
}

command="${1:-}"
case $command in
  patch)
    preflightCheck
    releasePatch
    setNextDevelopmentVersion
    pushRelease
    ;;
  minor)
    preflightCheck
    releaseMinor
    setNextDevelopmentVersion
    pushRelease
    ;;
  major)
    preflightCheck
    releaseMajor
    setNextDevelopmentVersion
    pushRelease
    ;;
  setversion)
    setVersion "${2:-}"
    ;;
  -h|--help)
    usage
    ;;
  *)
    echo "Invalid command"
    usage
    exit 1
    ;;
esac
